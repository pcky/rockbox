/* Spike B: the decision point.
 *
 * Proves (or disproves) that Rockbox's never-returning main() can coexist with
 * live video, audio, input and a ~100Hz tick in a single-threaded Asyncify
 * build -- with NO SDL, NO pthreads, NO PROXY_TO_PTHREAD, NO
 * emscripten_set_main_loop, and NO cross-origin isolation.
 *
 * If this passes, it retires both costs Phase 0 left on the table: the
 * "restructure apps/main.c to yield" work and the permanent COOP/COEP hosting
 * requirement.
 *
 * The surface is deliberately ypr0-shaped rather than SDL-shaped:
 *   - video: a framebuffer + putImageData, like lcd-memframe.c's lcd_update()
 *   - audio: a pull ring buffer, like pcm_play_dma_complete_callback()
 *   - input: DOM events latched into a bitmask, like button_read_device()
 *
 * The busy fiber is the point of the whole exercise. Rockbox only reaches
 * core_sleep() when nothing is runnable (thread.c:1044-1051), but during
 * playback the codec thread is always runnable -- so a naive port would never
 * yield and would freeze the tab. Press 'b' to toggle it and watch the
 * difference.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <math.h>

#include <emscripten/fiber.h>
#include <emscripten/stack.h>
#include <emscripten/emscripten.h>
#include <emscripten/threading.h>   /* emscripten_is_main_browser_thread only */

#define MAXTHREADS 16

#define WASM_ASYNCIFY_STACK_SIZE 0x4000   /* 16 KiB, per spike A's high-water */
#define WORKER_C_STACK_SIZE      0x4000   /* 16 KiB = DEFAULT_STACK_SIZE */

/* The idle fiber gets a big stack: browser callbacks that re-enter wasm while
 * we are unwound land HERE rather than on a thread's small stack. */
#define IDLE_C_STACK_SIZE        0x40000  /* 256 KiB */
#define IDLE_ASYNCIFY_STACK_SIZE 0x10000  /*  64 KiB */

/* Hand the browser a slice at least this often, even when threads are busy. */
#define WASM_BROWSER_SLICE_MS    8

#define HZ 100                            /* Rockbox tick rate */

#define LCD_WIDTH  320
#define LCD_HEIGHT 240

#define SAMPLE_RATE   44100
#define AUDIO_CHUNK   2048                /* frames per pushed chunk */
#define RING_TARGET   4                   /* chunks to keep queued */

/* ------------------------------------------------------------------ *
 * Browser glue -- stands in for lcd-wasm.c / pcm-wasm.c / button-wasm.c
 * ------------------------------------------------------------------ */
EM_JS(void, js_init_canvas, (int w, int h), {
    var c = document.getElementById('canvas');
    if (!c) {
        c = document.createElement('canvas');
        c.id = 'canvas';
        document.body.appendChild(c);
    }
    c.width = w; c.height = h;
    c.style.width = (w * 2) + 'px';
    c.style.imageRendering = 'pixelated';
    Module.__ctx = c.getContext('2d');
    Module.__img = Module.__ctx.createImageData(w, h);

    var d = document.createElement('pre');
    d.id = 'stats';
    d.style.font = '13px monospace';
    document.body.appendChild(d);
});

/* The lcd_update() equivalent: blit the whole framebuffer. */
EM_JS(void, js_blit, (const uint8_t *buf, int w, int h), {
    Module.__img.data.set(HEAPU8.subarray(buf, buf + w * h * 4));
    Module.__ctx.putImageData(Module.__img, 0, 0);
});

EM_JS(void, js_stats, (const char *s), {
    var e = document.getElementById('stats');
    if (e) e.textContent = UTF8ToString(s);
});

EM_JS(void, js_init_input, (), {
    Module.__keys = 0;
    Module.__keyevents = 0;
    Module.__busytoggle = 0;
    Module.__janktoggle = 0;
    var map = {ArrowUp:1, ArrowDown:2, ArrowLeft:4, ArrowRight:8,
               Enter:16, ' ':32};
    window.addEventListener('keydown', function(e) {
        if (e.key === 'b') { Module.__busytoggle = 1; }
        if (e.key === 'j') { Module.__janktoggle = 1; }
        if (map[e.key] !== undefined) {
            Module.__keys |= map[e.key];
            Module.__keyevents++;
            e.preventDefault();
        }
    });
    window.addEventListener('keyup', function(e) {
        if (map[e.key] !== undefined) Module.__keys &= ~map[e.key];
    });
});

EM_JS(int, js_read_keys, (), { return Module.__keys | 0; });
EM_JS(int, js_key_events, (), { return Module.__keyevents | 0; });
EM_JS(int, js_take_busy_toggle, (), {
    var t = Module.__busytoggle | 0; Module.__busytoggle = 0; return t;
});
EM_JS(int, js_take_jank_toggle, (), {
    var t = Module.__janktoggle | 0; Module.__janktoggle = 0; return t;
});

/* Audio deliberately uses a MAIN-THREAD ScriptProcessorNode, not an
 * AudioWorklet. A worklet runs on its own audio thread and would keep playing
 * even if we never yielded -- masking exactly the failure this spike exists to
 * detect. Underruns here are a direct measure of "did the main thread get a
 * turn in time". (A real pcm-wasm.c should use an AudioWorklet fed by
 * postMessage, which needs no SharedArrayBuffer either.) */
EM_JS(int, js_init_audio, (int rate, int bufsize), {
    try {
        var AC = window.AudioContext || window.webkitAudioContext;
        var ac = new AC({ sampleRate: rate });
        Module.__ac = ac;
        Module.__ring = [];
        Module.__underruns = 0;
        Module.__cbs = 0;
        var sp = ac.createScriptProcessor(bufsize, 0, 2);
        sp.onaudioprocess = function(e) {
            Module.__cbs++;
            var l = e.outputBuffer.getChannelData(0);
            var r = e.outputBuffer.getChannelData(1);
            var chunk = Module.__ring.shift();
            if (!chunk) { Module.__underruns++; l.fill(0); r.fill(0); return; }
            l.set(chunk); r.set(chunk);
        };
        sp.connect(ac.destination);
        Module.__sp = sp;
        var resume = function() { if (ac.state !== 'running') ac.resume(); };
        window.addEventListener('click', resume);
        window.addEventListener('keydown', resume);
        return 1;
    } catch (e) {
        console.log('audio init failed: ' + e);
        return 0;
    }
});

EM_JS(int,  js_ring_depth, (), { return Module.__ring ? Module.__ring.length : 0; });
EM_JS(int,  js_audio_cbs,  (), { return Module.__cbs | 0; });
EM_JS(int,  js_underruns,  (), { return Module.__underruns | 0; });
EM_JS(int,  js_audio_running, (), {
    return Module.__ac ? (Module.__ac.state === 'running' ? 1 : 0) : -1;
});
EM_JS(void, js_push_audio, (const float *p, int n), {
    if (!Module.__ring) return;
    Module.__ring.push(new Float32Array(HEAPF32.subarray(p >> 2, (p >> 2) + n)));
});

/* ------------------------------------------------------------------ *
 * Fiber engine -- identical in shape to spike A / the intended thread-wasm.c
 * ------------------------------------------------------------------ */
struct regs
{
    void (*start)(void);
    void *uc;
    uintptr_t sp;
    size_t stack_size;
    uintptr_t stack;
    void (*entry)(void);
    emscripten_fiber_t fiber;
};

struct thread
{
    struct regs context;
    const char *name;
    int id;
    bool in_use;
    bool exited;
    bool blocked;          /* stands in for STATE_BLOCKED */
};

static struct thread threads[MAXTHREADS];
static struct thread *running;
static unsigned long total_switches;

static uint8_t asyncify_stacks[MAXTHREADS][WASM_ASYNCIFY_STACK_SIZE]
    __attribute__((aligned(16)));
static bool asyncify_slot_used[MAXTHREADS];
static uint8_t worker_stacks[MAXTHREADS][WORKER_C_STACK_SIZE]
    __attribute__((aligned(16)));

static void *alloc_asyncify_stack(void)
{
    for (int i = 0; i < MAXTHREADS; i++)
        if (!asyncify_slot_used[i])
        {
            asyncify_slot_used[i] = true;
            return asyncify_stacks[i];
        }
    abort();
}

static emscripten_fiber_t *cur_fiber;

/* --- the idle fiber and the browser trip --- */
static emscripten_fiber_t  idle_fiber;
static emscripten_fiber_t *idle_return;
static unsigned            idle_sleep_ms;
static double              last_browser_ms;
static uint8_t idle_c_stack[IDLE_C_STACK_SIZE]        __attribute__((aligned(16)));
static uint8_t idle_a_stack[IDLE_ASYNCIFY_STACK_SIZE] __attribute__((aligned(16)));

static unsigned long browser_visits;

static void idle_fiber_main(void *arg)
{
    (void)arg;
    for (;;)
    {
        /* Unwinds the entire wasm stack out to JS. The browser services
         * rendering, audio callbacks, input and timers right here. */
        emscripten_sleep(idle_sleep_ms);

        emscripten_fiber_t *back = idle_return;
        cur_fiber = back;
        emscripten_fiber_swap(&idle_fiber, back);
    }
}

/* How long the browser went unserviced. This, not fps, is the number that
 * matters: it is exactly the jank a user would feel, and it is bounded by how
 * long Rockbox code runs between yield points -- NOT by WASM_BROWSER_SLICE_MS,
 * because the slice check in store_context() only runs when someone switches. */
static double max_visit_gap_ms;
static double max_visit_gap_window;

static void wasm_visit_browser(unsigned ms)
{
    double gap = emscripten_get_now() - last_browser_ms;
    if (gap > max_visit_gap_ms)
        max_visit_gap_ms = gap;
    if (gap > max_visit_gap_window)
        max_visit_gap_window = gap;

    idle_sleep_ms = ms;
    idle_return   = cur_fiber;
    cur_fiber     = &idle_fiber;
    browser_visits++;
    emscripten_fiber_swap(idle_return, &idle_fiber);
    last_browser_ms = emscripten_get_now();
}

/* --- tick, driven from the yield point (mirrors kernel-sdl.c:166-177) --- */
static double tick_epoch_ms;
static long current_tick;
static unsigned long tick_task_runs;

static void wasm_tick_catchup(void)
{
    long new_tick = (long)((emscripten_get_now() - tick_epoch_ms) / (1000 / HZ));
    while (new_tick != current_tick)
    {
        current_tick++;
        tick_task_runs++;   /* stands in for call_tick_tasks() */
    }
}

static void thread_exit(void);

static void init_main_thread(void *addr)
{
    struct regs *r = (struct regs *)addr;

    r->start = NULL;
    r->stack_size = 0;
    r->uc = alloc_asyncify_stack();
    emscripten_fiber_init_from_current_context(&r->fiber, r->uc,
                                               WASM_ASYNCIFY_STACK_SIZE);
    cur_fiber = &r->fiber;

    emscripten_fiber_init(&idle_fiber, idle_fiber_main, NULL,
                          idle_c_stack, sizeof(idle_c_stack),
                          idle_a_stack, sizeof(idle_a_stack));

    tick_epoch_ms = last_browser_ms = emscripten_get_now();
}

static void start_thread(void *arg)
{
    struct regs *r = (struct regs *)arg;
    r->entry();
    thread_exit();
}

static inline void store_context(void *addr)
{
    struct regs *r = (struct regs *)addr;

    r->sp = (uintptr_t)emscripten_stack_get_current();

    /* This is where a native target's tick ISR would fire. Advance the tick,
     * and honour our obligation to let the browser run -- without this, a
     * permanently-runnable thread freezes the tab. */
    wasm_tick_catchup();

    if (emscripten_get_now() - last_browser_ms >= WASM_BROWSER_SLICE_MS)
        wasm_visit_browser(0);
}

static inline void load_context(const void *addr)
{
    struct regs *r = (struct regs *)addr;

    if (r->start)
    {
        r->entry = r->start;
        r->uc = alloc_asyncify_stack();
        emscripten_fiber_init(&r->fiber, start_thread, r,
                              (void *)r->stack, r->stack_size,
                              r->uc, WASM_ASYNCIFY_STACK_SIZE);
        r->start = NULL;
    }

    emscripten_fiber_t *from = cur_fiber;
    cur_fiber = &r->fiber;
    emscripten_fiber_swap(from, &r->fiber);
}

static struct thread *pick_next(struct thread *cur)
{
    int start = cur ? cur->id : 0;
    for (int n = 1; n <= MAXTHREADS; n++)
    {
        struct thread *t = &threads[(start + n) % MAXTHREADS];
        if (t->in_use && !t->exited && !t->blocked)
            return t;
    }
    return NULL;
}

static void switch_thread(void)
{
    struct thread *cur = running;

    if (cur)
        store_context(&cur->context);

    struct thread *next = pick_next(cur);
    if (!next)
    {
        /* Nothing runnable: this is Rockbox's core_sleep() path. */
        wasm_visit_browser(1);
        wasm_tick_catchup();
        next = pick_next(cur);
        if (!next)
            next = cur;
    }

    total_switches++;
    running = next;
    load_context(&next->context);
}

static void thread_exit(void)
{
    running->exited = true;
    running->in_use = false;
    running = NULL;
    switch_thread();
    __builtin_unreachable();
}

static int create_thread(void (*function)(void), const char *name)
{
    for (int i = 1; i < MAXTHREADS; i++)
    {
        struct thread *t = &threads[i];
        if (t->in_use)
            continue;
        memset(t, 0, sizeof(*t));
        t->id = i;
        t->name = name;
        t->in_use = true;
        t->context.stack_size = WORKER_C_STACK_SIZE;
        t->context.stack = (uintptr_t)worker_stacks[i];
        t->context.start = function;
        return i;
    }
    return -1;
}

/* ------------------------------------------------------------------ *
 * Workload
 * ------------------------------------------------------------------ */
static uint8_t framebuffer[LCD_WIDTH * LCD_HEIGHT * 4];
static float   audio_chunk[AUDIO_CHUNK];
static unsigned long frames;
static unsigned long busy_iterations;
static bool busy_enabled = true;
static int  audio_phase;

/* PCM fiber: refill the ring, then block. This is the pull model --
 * pcm_play_dma_complete_callback() equivalent. */
static void pcm_thread(void)
{
    for (;;)
    {
        while (js_ring_depth() < RING_TARGET)
        {
            for (int i = 0; i < AUDIO_CHUNK; i++)
            {
                audio_chunk[i] = 0.08f * sinf(2.0f * (float)M_PI * 440.0f
                                              * audio_phase / SAMPLE_RATE);
                audio_phase++;
            }
            js_push_audio(audio_chunk, AUDIO_CHUNK);
        }
        switch_thread();
    }
}

/* The codec-thread analogue: permanently runnable, never blocks. Rockbox never
 * reaches core_sleep() while this exists, so this is what a real port faces
 * during playback.
 *
 * busy_burn_ms is how long it computes between yields:
 *   5ms  -- a well-behaved codec calling ci->yield() regularly
 *   50ms -- a pathological one that hogs the CPU
 * Toggle with 'j' to see the difference in max-jank. The browser slice in
 * store_context() cannot help inside a burn; only the burn length bounds jank. */
static double busy_burn_ms = 5.0;

static void busy_thread(void)
{
    for (;;)
    {
        if (busy_enabled)
        {
            double t0 = emscripten_get_now();
            volatile double acc = 0;
            while (emscripten_get_now() - t0 < busy_burn_ms)
                for (int i = 0; i < 500; i++)
                    acc += i * 0.5;
            busy_iterations++;
        }
        switch_thread();
    }
}

static void draw_frame(void)
{
    memset(framebuffer, 0, sizeof(framebuffer));

    int x = (int)((frames * 2) % LCD_WIDTH);
    for (int y = LCD_HEIGHT / 2 - 12; y < LCD_HEIGHT / 2 + 12; y++)
        for (int i = 0; i < 48; i++)
        {
            int px = (x + i) % LCD_WIDTH;
            uint8_t *p = &framebuffer[(y * LCD_WIDTH + px) * 4];
            p[0] = 0; p[1] = 200; p[2] = 255; p[3] = 255;
        }

    /* keys light up a row of blocks along the bottom */
    int keys = js_read_keys();
    for (int k = 0; k < 6; k++)
        if (keys & (1 << k))
            for (int y = LCD_HEIGHT - 30; y < LCD_HEIGHT - 10; y++)
                for (int i = 0; i < 40; i++)
                {
                    uint8_t *p = &framebuffer[(y * LCD_WIDTH + k * 45 + 6 + i) * 4];
                    p[0] = 255; p[1] = 180; p[2] = 0; p[3] = 255;
                }

    js_blit(framebuffer, LCD_WIDTH, LCD_HEIGHT);
    frames++;
}

int main(void)
{
    printf("=== rockbox wasm spike B: fibers + canvas + audio, blocking main() ===\n");
    printf("on browser main thread: %d\n", emscripten_is_main_browser_thread());

    memset(&threads[0], 0, sizeof(threads[0]));
    threads[0].id = 0;
    threads[0].name = "main";
    threads[0].in_use = true;
    init_main_thread(&threads[0].context);
    running = &threads[0];

    js_init_canvas(LCD_WIDTH, LCD_HEIGHT);
    js_init_input();
    int audio_ok = js_init_audio(SAMPLE_RATE, AUDIO_CHUNK);
    printf("canvas ok, input ok, audio init %s\n", audio_ok ? "ok" : "FAILED");

    create_thread(pcm_thread, "pcm");
    create_thread(busy_thread, "busy");

    printf("threads created; entering blocking while(1) loop "
           "(main() will never return)\n");
    printf("press 'b' to toggle the busy fiber, arrows/enter/space for input\n");

    double t0 = emscripten_get_now();
    double last_report = t0;
    unsigned long last_frames = 0, last_ticks = 0;
    int last_cbs = 0;
    bool reported_pass = false;
    char stats[512];

    /* The whole point: a conventional never-returning loop, exactly the shape
     * of apps/main.c:170 -> root_menu(). No emscripten_set_main_loop. */
    for (;;)
    {
        draw_frame();

        if (js_take_busy_toggle())
        {
            busy_enabled = !busy_enabled;
            printf("[input] busy fiber %s\n", busy_enabled ? "ENABLED" : "disabled");
            max_visit_gap_ms = 0;
        }

        if (js_take_jank_toggle())
        {
            busy_burn_ms = (busy_burn_ms > 20.0) ? 5.0 : 50.0;
            printf("[input] busy burn = %.0f ms/yield (%s codec)\n", busy_burn_ms,
                   busy_burn_ms > 20.0 ? "PATHOLOGICAL" : "well-behaved");
            max_visit_gap_ms = 0;
        }

        switch_thread();

        double now = emscripten_get_now();
        if (now - last_report >= 1000.0)
        {
            double secs = (now - last_report) / 1000.0;
            double fps = (frames - last_frames) / secs;
            double tickrate = (current_tick - (long)last_ticks) / secs;
            int cbs = js_audio_cbs();
            int under = js_underruns();
            double elapsed = (now - t0) / 1000.0;

            snprintf(stats, sizeof(stats),
                     "elapsed   %.0fs\n"
                     "fps       %.1f\n"
                     "tick      %.1f Hz (target %d)\n"
                     "audio     %d cbs/s, ring %d, underruns %d, ctx %s\n"
                     "busy      %s, %.0f ms/yield (%lu iterations)\n"
                     "jank      %.1f ms worst this second, %.1f ms worst overall\n"
                     "switches  %lu   browser visits %lu\n"
                     "keys      0x%02x, %d events\n"
                     "\n[b] toggle busy fiber   [j] toggle 5ms/50ms burn\n",
                     elapsed, fps, tickrate, HZ,
                     (int)((cbs - last_cbs) / secs), js_ring_depth(), under,
                     js_audio_running() == 1 ? "running" :
                     (js_audio_running() == 0 ? "suspended (click page)" : "none"),
                     busy_enabled ? "ENABLED" : "disabled", busy_burn_ms,
                     busy_iterations,
                     max_visit_gap_window, max_visit_gap_ms,
                     total_switches, browser_visits,
                     js_read_keys(), js_key_events());
            js_stats(stats);

            printf("t=%.0fs fps=%.1f tick=%.1fHz audio_cbs/s=%d underruns=%d "
                   "ring=%d busy=%d/%.0fms jank=%.1fms switches=%lu visits=%lu\n",
                   elapsed, fps, tickrate, (int)((cbs - last_cbs) / secs),
                   under, js_ring_depth(), busy_enabled, busy_burn_ms,
                   max_visit_gap_window, total_switches, browser_visits);

            /* Declare the result once we have 10s of evidence with the busy
             * fiber running -- that is the configuration that matters. */
            if (!reported_pass && elapsed >= 10.0)
            {
                /* Judge the architecture, not the throughput. Video is "live"
                 * if it keeps rendering; jank is reported separately because
                 * it is bounded by codec yield frequency, not by this design. */
                bool video_ok = fps > 5.0;
                bool tick_ok  = tickrate > HZ * 0.90 && tickrate < HZ * 1.10;
                bool audio_running = js_audio_running() == 1;
                bool audio_ok2 = !audio_running || (cbs > last_cbs && under == 0);

                printf("RESULT: %s (video=%s tick=%s audio=%s busy=%s)\n",
                       (video_ok && tick_ok && audio_ok2) ? "PASS" : "FAIL",
                       video_ok ? "ok" : "BAD",
                       tick_ok ? "ok" : "BAD",
                       !audio_running ? "suspended" : (audio_ok2 ? "ok" : "BAD"),
                       busy_enabled ? "enabled" : "DISABLED");
                printf("  worst browser stall: %.1f ms "
                       "(bounded by codec yield interval, currently %.0f ms)\n",
                       max_visit_gap_ms, busy_burn_ms);
                if (!audio_running)
                    printf("  NOTE: click the page to start audio, "
                           "then watch underruns\n");
                reported_pass = true;
            }

            last_report = now;
            last_frames = frames;
            last_ticks = (unsigned long)current_tick;
            last_cbs = cbs;
            max_visit_gap_window = 0;
        }
    }

    return 0;
}
