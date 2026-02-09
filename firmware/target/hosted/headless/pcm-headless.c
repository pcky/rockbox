/***************************************************************************
 * Headless hosted PCM backend: writes PCM stream to a WAV file.
 ****************************************************************************/

#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "config.h"
#include "pcm.h"
#include "pcm-internal.h"
#include "pcm_sampr.h"

static pthread_mutex_t pcm_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pcm_cond = PTHREAD_COND_INITIALIZER;
static bool pcm_mtx_ready;

static const void *pcm_data;
static size_t pcm_data_size;
static bool pcm_active;
static bool pcm_running;
static pthread_t pcm_tid;

enum headless_output_mode
{
    HEADLESS_OUTPUT_WAV = 0,
    HEADLESS_OUTPUT_PCM_PIPE,
};

static enum headless_output_mode output_mode = HEADLESS_OUTPUT_WAV;
static int wav_fd = -1;
static int pipe_fd = -1;
static bool pipe_fd_owned;
static pid_t aplay_pid = -1;
static uint32_t wav_data_bytes;
static unsigned long wav_rate;
static unsigned wav_bytes_per_sample = 2;

static useconds_t pcm_chunk_duration_us(size_t bytes)
{
    /* Stereo PCM */
    if (wav_rate == 0)
        return 0;

    return (useconds_t)(((uint64_t)bytes * 1000000ull) /
                        ((uint64_t)wav_rate * 2ull * wav_bytes_per_sample));
}

static void pcm_mutex_init_once(void)
{
    if (pcm_mtx_ready)
        return;

    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&pcm_mtx, &attr);
    pthread_mutexattr_destroy(&attr);
    pcm_mtx_ready = true;
}

static void wav_write_header(uint32_t data_size, unsigned long sample_rate)
{
    uint8_t h[44];
    uint32_t byte_rate = (uint32_t)sample_rate * 2u * wav_bytes_per_sample;
    uint16_t block_align = 2u * wav_bytes_per_sample;
    uint16_t bits_per_sample = (uint16_t)(wav_bytes_per_sample * 8u);
    uint32_t chunk_size = 36u + data_size;

    memset(h, 0, sizeof(h));
    memcpy(h + 0, "RIFF", 4);
    h[4] = (uint8_t)(chunk_size & 0xff);
    h[5] = (uint8_t)((chunk_size >> 8) & 0xff);
    h[6] = (uint8_t)((chunk_size >> 16) & 0xff);
    h[7] = (uint8_t)((chunk_size >> 24) & 0xff);
    memcpy(h + 8, "WAVEfmt ", 8);
    h[16] = 16; /* PCM fmt chunk size */
    h[20] = 1;  /* PCM */
    h[22] = 2;  /* stereo */
    h[24] = (uint8_t)(sample_rate & 0xff);
    h[25] = (uint8_t)((sample_rate >> 8) & 0xff);
    h[26] = (uint8_t)((sample_rate >> 16) & 0xff);
    h[27] = (uint8_t)((sample_rate >> 24) & 0xff);
    h[28] = (uint8_t)(byte_rate & 0xff);
    h[29] = (uint8_t)((byte_rate >> 8) & 0xff);
    h[30] = (uint8_t)((byte_rate >> 16) & 0xff);
    h[31] = (uint8_t)((byte_rate >> 24) & 0xff);
    h[32] = (uint8_t)(block_align & 0xff);
    h[33] = (uint8_t)((block_align >> 8) & 0xff);
    h[34] = (uint8_t)(bits_per_sample & 0xff);
    h[35] = (uint8_t)((bits_per_sample >> 8) & 0xff);
    memcpy(h + 36, "data", 4);
    h[40] = (uint8_t)(data_size & 0xff);
    h[41] = (uint8_t)((data_size >> 8) & 0xff);
    h[42] = (uint8_t)((data_size >> 16) & 0xff);
    h[43] = (uint8_t)((data_size >> 24) & 0xff);

    lseek(wav_fd, 0, SEEK_SET);
    write(wav_fd, h, sizeof(h));
}

static void wav_update_sizes(uint32_t data_size)
{
    uint8_t v[4];
    uint32_t chunk_size = 36u + data_size;

    v[0] = (uint8_t)(chunk_size & 0xff);
    v[1] = (uint8_t)((chunk_size >> 8) & 0xff);
    v[2] = (uint8_t)((chunk_size >> 16) & 0xff);
    v[3] = (uint8_t)((chunk_size >> 24) & 0xff);
    pwrite(wav_fd, v, sizeof(v), 4);

    v[0] = (uint8_t)(data_size & 0xff);
    v[1] = (uint8_t)((data_size >> 8) & 0xff);
    v[2] = (uint8_t)((data_size >> 16) & 0xff);
    v[3] = (uint8_t)((data_size >> 24) & 0xff);
    pwrite(wav_fd, v, sizeof(v), 40);
}

static void wav_close(void)
{
    if (wav_fd < 0)
        return;

    wav_write_header(wav_data_bytes, wav_rate);
    close(wav_fd);
    wav_fd = -1;
}

static void output_close(void)
{
    if (output_mode == HEADLESS_OUTPUT_PCM_PIPE)
    {
        if (pipe_fd >= 0 && pipe_fd_owned)
            close(pipe_fd);
        pipe_fd = -1;
        pipe_fd_owned = false;

        if (aplay_pid > 0)
        {
            int st;
            waitpid(aplay_pid, &st, 0);
            aplay_pid = -1;
        }
    }
    else
    {
        wav_close();
    }
}

static bool output_open_aplay(void)
{
    int fds[2];
    char rate[16];
    const char *fmt = (wav_bytes_per_sample == 4) ? "S32_LE" : "S16_LE";

    if (pipe(fds) != 0)
        return false;

    aplay_pid = fork();
    if (aplay_pid < 0)
    {
        close(fds[0]);
        close(fds[1]);
        aplay_pid = -1;
        return false;
    }

    if (aplay_pid == 0)
    {
        dup2(fds[0], STDIN_FILENO);
        close(fds[0]);
        close(fds[1]);
        snprintf(rate, sizeof(rate), "%lu", wav_rate);
        execlp("aplay", "aplay", "-q", "-t", "raw",
               "-f", fmt, "-c", "2", "-r", rate, "-", (char *)NULL);
        _exit(127);
    }

    close(fds[0]);
    pipe_fd = fds[1];
    pipe_fd_owned = true;
    output_mode = HEADLESS_OUTPUT_PCM_PIPE;
    fprintf(stderr, "headlessapp: writing raw PCM to aplay stdin (%lu Hz, %u-bit stereo)\n",
            wav_rate, wav_bytes_per_sample * 8);
    return true;
}

static bool output_open(void)
{
    const char *pipe_path = getenv("ROCKBOX_HEADLESS_PCM_PIPE");
    const char *aplay_auto = getenv("ROCKBOX_HEADLESS_APLAY");
    wav_rate = pcm_sampr;
#if defined(PCM_NATIVE_BITDEPTH) && PCM_NATIVE_BITDEPTH > 16
    wav_bytes_per_sample = 4;
#else
    wav_bytes_per_sample = 2;
#endif

    if (aplay_auto && *aplay_auto && strcmp(aplay_auto, "0") != 0)
        return output_open_aplay();

    if (pipe_path && *pipe_path)
    {
        output_mode = HEADLESS_OUTPUT_PCM_PIPE;
        if (!strcmp(pipe_path, "-"))
        {
            pipe_fd = STDOUT_FILENO;
            pipe_fd_owned = false;
        }
        else
        {
            pipe_fd = open(pipe_path, O_WRONLY);
            pipe_fd_owned = (pipe_fd >= 0);
        }

        if (pipe_fd >= 0)
        {
            fprintf(stderr, "headlessapp: writing raw PCM to %s (%lu Hz, %u-bit stereo)\n",
                    pipe_path, wav_rate, wav_bytes_per_sample * 8);
            return true;
        }

        fprintf(stderr, "headlessapp: failed to open PCM pipe %s\n", pipe_path);
        return false;
    }

    output_mode = HEADLESS_OUTPUT_WAV;
    const char *path = getenv("ROCKBOX_HEADLESS_WAV");
    if (path == NULL || *path == '\0')
        path = "output.wav";

    wav_data_bytes = 0;
    wav_fd = open(path, O_CREAT | O_WRONLY | O_TRUNC, 0666);
    if (wav_fd >= 0)
    {
        wav_write_header(0, wav_rate);
        fprintf(stderr, "headlessapp: writing WAV to %s (%lu Hz)\n", path, wav_rate);
        return true;
    }

    return false;
}

static bool output_is_open(void)
{
    return wav_fd >= 0 || pipe_fd >= 0;
}

static ssize_t output_write(const void *data, size_t size)
{
    if (output_mode == HEADLESS_OUTPUT_PCM_PIPE)
        return pipe_fd >= 0 ? write(pipe_fd, data, size) : -1;

    if (wav_fd < 0)
        return -1;

    ssize_t wr = write(wav_fd, data, size);
    if (wr > 0)
    {
        wav_data_bytes += (uint32_t)wr;
        wav_update_sizes(wav_data_bytes);
    }
    return wr;
}

static void *pcm_writer(void *arg)
{
    (void)arg;

    pthread_mutex_lock(&pcm_mtx);

    while (pcm_running)
    {
        while (pcm_running && (!pcm_active || pcm_data_size == 0))
            pthread_cond_wait(&pcm_cond, &pcm_mtx);

        if (!pcm_running)
            break;

        if (!output_is_open() && !output_open())
            break;

        /* Emulate DMA "chunk started" notifications so software-volume
           double buffering can prepare the next block each cycle. */
        pcm_play_dma_status_callback(PCM_DMAST_STARTED);

        const void *data = pcm_data;
        size_t size = pcm_data_size;

        pthread_mutex_unlock(&pcm_mtx);

        if (size > 0)
        {
            ssize_t wr = output_write(data, size);
            if (wr > 0)
                usleep(pcm_chunk_duration_us((size_t)wr));
        }

        pthread_mutex_lock(&pcm_mtx);

        if (!pcm_active)
            continue;

        if (!pcm_play_dma_complete_callback(PCM_DMAST_OK, &pcm_data, &pcm_data_size))
        {
            pcm_active = false;
            /* Keep raw pipe output open across track boundaries so an
               external player (aplay) does not see EOF and exit. */
            if (output_mode == HEADLESS_OUTPUT_WAV)
                output_close();
        }
    }

    output_close();
    pthread_mutex_unlock(&pcm_mtx);
    return NULL;
}

void pcm_play_lock(void)
{
    pcm_mutex_init_once();
    pthread_mutex_lock(&pcm_mtx);
}

void pcm_play_unlock(void)
{
    pthread_mutex_unlock(&pcm_mtx);
}

void pcm_dma_apply_settings(void)
{
    pthread_mutex_lock(&pcm_mtx);
    if (output_mode == HEADLESS_OUTPUT_WAV && wav_fd >= 0 && wav_rate != pcm_sampr)
    {
        output_close();
        output_open();
    }
    else
        wav_rate = pcm_sampr;
    pthread_mutex_unlock(&pcm_mtx);
}

void pcm_play_dma_start(const void *addr, size_t size)
{
    pthread_mutex_lock(&pcm_mtx);
    pcm_data = addr;
    pcm_data_size = size;
    pcm_active = true;
    pthread_cond_signal(&pcm_cond);
    pthread_mutex_unlock(&pcm_mtx);
}

void pcm_play_dma_stop(void)
{
    pthread_mutex_lock(&pcm_mtx);
    pcm_active = false;
    pcm_data = NULL;
    pcm_data_size = 0;
    /* Keep raw pipe output open across stop/start transitions. */
    if (output_mode == HEADLESS_OUTPUT_WAV)
        output_close();
    pthread_mutex_unlock(&pcm_mtx);
}

void pcm_play_dma_init(void)
{
    pcm_mutex_init_once();
    fprintf(stderr, "headlessapp: pcm_play_dma_init\n");
    pcm_running = true;
    pcm_active = false;
    pcm_data = NULL;
    pcm_data_size = 0;
    pthread_create(&pcm_tid, NULL, pcm_writer, NULL);
}

void pcm_play_dma_postinit(void)
{
}
