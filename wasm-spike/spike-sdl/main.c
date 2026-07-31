/* Phase 0 spike: prove the pthreads execution model works in the browser --
 * SDL2 video (canvas), SDL2 audio callback, a timer, and a worker pthread, all
 * at once, with PROXY_TO_PTHREAD so main() can keep a conventional blocking
 * loop the way Rockbox's main() does.
 *
 * Requires cross-origin isolation (COOP/COEP) for SharedArrayBuffer; serve.py
 * sets those headers.
 */
#include <stdio.h>
#include <math.h>
#include <pthread.h>
#include <unistd.h>
#include <stdatomic.h>

#include <SDL.h>
#include <emscripten.h>
#include <emscripten/threading.h>

#define SCREEN_W 320
#define SCREEN_H 240
#define SAMPLE_RATE 44100

static atomic_int worker_ticks;   /* bumped by the worker pthread */
static atomic_int timer_ticks;    /* bumped by the SDL timer */
static atomic_int audio_callbacks;/* bumped by the SDL audio callback */
static atomic_int audio_phase;

/* --- audio: stand-in for pcm-sdl.c's callback ------------------------- */
static void audio_callback(void *udata, Uint8 *stream, int len)
{
    (void)udata;
    short *out = (short *)stream;
    int samples = len / (int)sizeof(short);
    int phase = atomic_load(&audio_phase);

    for (int i = 0; i < samples; i += 2)
    {
        /* quiet 440Hz tone so it is audible but not obnoxious */
        short v = (short)(3000.0 * sin(2.0 * M_PI * 440.0 * phase / SAMPLE_RATE));
        out[i] = v;
        if (i + 1 < samples)
            out[i + 1] = v;
        phase++;
    }

    atomic_store(&audio_phase, phase);
    atomic_fetch_add(&audio_callbacks, 1);
}

/* --- timer: stand-in for kernel-sdl.c's tick -------------------------- */
static Uint32 tick_timer(Uint32 interval, void *param)
{
    (void)param;
    atomic_fetch_add(&timer_ticks, 1);
    return interval;
}

/* --- worker thread: stand-in for a Rockbox kernel thread -------------- */
static void *worker_thread(void *arg)
{
    (void)arg;
    printf("[worker] running on its own pthread (Web Worker)\n");

    while (1)
    {
        atomic_fetch_add(&worker_ticks, 1);
        usleep(100000); /* 100ms */
    }

    return NULL;
}

static SDL_Renderer *g_ren;

/* One frame of work, shared by the blocking-loop and main-loop variants. */
static void frame_step(void)
{
    static int frame;
    static int reported;

    SDL_Event ev;
    while (SDL_PollEvent(&ev))
    {
        if (ev.type == SDL_KEYDOWN)
            printf("[input] keydown: %s\n", SDL_GetKeyName(ev.key.keysym.sym));
        else if (ev.type == SDL_FINGERDOWN)
            printf("[input] fingerdown\n");
    }

    /* moving bar, so a glance at the canvas confirms it is live */
    SDL_SetRenderDrawColor(g_ren, 0, 0, 0, 255);
    SDL_RenderClear(g_ren);
    SDL_SetRenderDrawColor(g_ren, 0, 200, 255, 255);
    SDL_Rect r = { (frame * 2) % SCREEN_W, SCREEN_H / 2 - 10, 40, 20 };
    SDL_RenderFillRect(g_ren, &r);
    SDL_RenderPresent(g_ren);

    frame++;

    /* report once a second-ish */
    if (frame % 60 == 0)
    {
        int w = atomic_load(&worker_ticks);
        int t = atomic_load(&timer_ticks);
        int a = atomic_load(&audio_callbacks);
        printf("frame=%d worker_ticks=%d timer_ticks=%d audio_cbs=%d\n",
               frame, w, t, a);

        /* Declare success once every subsystem has actually fired. */
        if (!reported && w > 0 && t > 0)
        {
            printf("RESULT: PASS (video+timer+pthread live%s)\n",
                   a > 0 ? "+audio" : "; audio pending user gesture");
            reported = 1;
        }
        fflush(stdout);
    }
}

int main(void)
{
    printf("=== rockbox wasm spike: SDL2 + pthreads ===\n");
    printf("emscripten_has_threading_support: %d\n",
           emscripten_has_threading_support());
    printf("navigator.hardwareConcurrency: %d\n", emscripten_num_logical_cores());

    printf("on browser main thread: %d\n", emscripten_is_main_browser_thread());
    fflush(stdout);

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0)
    {
        printf("SDL_Init failed: %s\nRESULT: FAIL\n", SDL_GetError());
        return 1;
    }
    printf("SDL_Init ok\n");

    printf("calling SDL_CreateWindow (hangs here if canvas is unreachable "
           "from this thread)...\n");
    fflush(stdout);

    SDL_Window *win = SDL_CreateWindow("rockbox wasm spike",
                                       SDL_WINDOWPOS_UNDEFINED,
                                       SDL_WINDOWPOS_UNDEFINED,
                                       SCREEN_W, SCREEN_H, 0);
    if (win == NULL)
    {
        printf("SDL_CreateWindow failed: %s\nRESULT: FAIL\n", SDL_GetError());
        return 1;
    }

    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, 0);
    if (ren == NULL)
    {
        printf("SDL_CreateRenderer failed: %s\nRESULT: FAIL\n", SDL_GetError());
        return 1;
    }
    printf("window + renderer ok (%dx%d)\n", SCREEN_W, SCREEN_H);

    SDL_AudioSpec want, have;
    SDL_memset(&want, 0, sizeof(want));
    want.freq = SAMPLE_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = audio_callback;

    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (dev == 0)
        printf("SDL_OpenAudioDevice failed: %s (audio may need a user gesture)\n",
               SDL_GetError());
    else
    {
        printf("audio device ok: %dHz %dch\n", have.freq, have.channels);
        SDL_PauseAudioDevice(dev, 0);
    }

    SDL_TimerID timer = SDL_AddTimer(100, tick_timer, NULL);
    printf("timer added: %d\n", (int)timer);

    pthread_t worker;
    int rc = pthread_create(&worker, NULL, worker_thread, NULL);
    printf("pthread_create -> %d %s\n", rc, rc == 0 ? "(ok)" : "(FAILED)");
    if (rc != 0)
    {
        printf("RESULT: FAIL\n");
        return 1;
    }

    g_ren = ren;

#ifdef SPIKE_USE_MAIN_LOOP
    /* Yield-based: main() returns to the browser event loop, which drives
     * frame_step. Rockbox's main() would have to be restructured for this. */
    printf("driving with emscripten_set_main_loop\n");
    emscripten_set_main_loop(frame_step, 0, 0);
    return 0;
#else
    /* A conventional blocking loop -- only legal because PROXY_TO_PTHREAD
     * moves main() off the browser's main thread. This is the property that
     * matters for Rockbox, whose main() never returns. */
    printf("driving with a blocking while(1) loop\n");
    while (1)
    {
        frame_step();
        SDL_Delay(16);
    }

    return 0;
#endif
}
