/* Phase 0 spike: pthreads AND dynamic linking at the same time.
 *
 * The two Phase 0 risks are usually tested separately, but Rockbox needs both
 * at once: kernel threads (main, playback, codec, PCM, voice) plus codecs
 * dlopen'd at runtime. Emscripten's MAIN_MODULE + -pthread combination is the
 * least-travelled path of the two, so prove it here rather than in Phase 3.
 *
 * Runs headless under node -- no browser or canvas needed.
 */
#include <stdio.h>
#include <pthread.h>
#include <dlfcn.h>
#include <stdatomic.h>
#include <unistd.h>

#ifdef SPIKE_USE_MAIN_LOOP
#include <emscripten.h>
#endif

#include "codec_api.h"

#define NUM_THREADS 4
#define ITERATIONS 5

static atomic_int loads_ok;
static atomic_int loads_failed;

/* Called from the side module, from several threads at once. */
int host_add(int a, int b)
{
    return a + b;
}

/* Stands in for a Rockbox codec thread: open a codec, decode, close, repeat. */
static void *codec_thread(void *arg)
{
    long id = (long)arg;

    for (int iter = 0; iter < ITERATIONS; iter++)
    {
        void *handle = dlopen("/codecs/sine.wasm", RTLD_NOW | RTLD_LOCAL);
        if (handle == NULL)
        {
            fprintf(stderr, "[thread %ld] dlopen failed: %s\n", id, dlerror());
            atomic_fetch_add(&loads_failed, 1);
            return NULL;
        }

        struct codec_header *hdr = dlsym(handle, "__header");
        if (hdr == NULL || hdr->lc_hdr.magic != CODEC_MAGIC)
        {
            fprintf(stderr, "[thread %ld] bad header\n", id);
            atomic_fetch_add(&loads_failed, 1);
            dlclose(handle);
            return NULL;
        }

        short pcm[8];
        int n = hdr->decode(pcm, 8);
        int sum = hdr->sum_via_host(20, 22);

        if (n != 8 || sum != 42)
        {
            fprintf(stderr, "[thread %ld] bad results n=%d sum=%d\n", id, n, sum);
            atomic_fetch_add(&loads_failed, 1);
            dlclose(handle);
            return NULL;
        }

        atomic_fetch_add(&loads_ok, 1);
        dlclose(handle);
        usleep(1000);
    }

    printf("[thread %ld] done: %d load/decode/close cycles\n", id, ITERATIONS);
    return NULL;
}

#ifdef SPIKE_USE_MAIN_LOOP
/* Polled from the event loop instead of joining the threads. */
static void poll_progress(void)
{
    static int polls;
    int ok = atomic_load(&loads_ok);
    int failed = atomic_load(&loads_failed);
    int expected = NUM_THREADS * ITERATIONS;

    if (++polls % 60 == 0)
        printf("polling: ok=%d failed=%d of %d\n", ok, failed, expected);

    if (ok + failed < expected)
    {
        /* ~10s at 60fps; if the threads were deadlocked on dlopen we would sit
         * here forever, so time out rather than hang like variant A did. */
        if (polls > 600)
        {
            printf("timed out: ok=%d failed=%d of %d\nRESULT: FAIL "
                   "(threads stuck -- likely dlopen deadlock)\n",
                   ok, failed, expected);
            emscripten_cancel_main_loop();
        }
        return;
    }

    printf("loads ok=%d failed=%d (expected %d)\n", ok, failed, expected);
    printf("RESULT: %s\n", (ok == expected && failed == 0) ? "PASS" : "FAIL");
    emscripten_cancel_main_loop();
}
#endif

int main(void)
{
    printf("=== rockbox wasm spike: pthreads + dlopen together ===\n");

    pthread_t threads[NUM_THREADS];

    for (long i = 0; i < NUM_THREADS; i++)
    {
        int rc = pthread_create(&threads[i], NULL, codec_thread, (void *)i);
        if (rc != 0)
        {
            printf("pthread_create(%ld) failed: %d\nRESULT: FAIL\n", i, rc);
            return 1;
        }
    }

#ifdef SPIKE_USE_MAIN_LOOP
    /* The variant-C arrangement: main() does NOT block. It hands control back
     * to the event loop, which is what keeps the main thread responsive enough
     * to service dlopen requests coming from the worker threads. Blocking here
     * in pthread_join instead is what deadlocks without PROXY_TO_PTHREAD.
     *
     * This is the combination Rockbox actually needs if it adopts a yielding
     * main loop: codec threads dlopen'ing while main() yields. */
    printf("main() yielding via emscripten_set_main_loop (not joining)\n");
    emscripten_set_main_loop(poll_progress, 0, 0);
    return 0;   /* returns to the event loop; poll_progress reports the result */
#else
    for (int i = 0; i < NUM_THREADS; i++)
        pthread_join(threads[i], NULL);

    int ok = atomic_load(&loads_ok);
    int failed = atomic_load(&loads_failed);
    int expected = NUM_THREADS * ITERATIONS;

    printf("loads ok=%d failed=%d (expected %d)\n", ok, failed, expected);

    if (ok == expected && failed == 0)
    {
        printf("RESULT: PASS\n");
        return 0;
    }

    printf("RESULT: FAIL\n");
    return 1;
#endif
}
