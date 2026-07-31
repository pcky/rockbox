/* Spike C: codec loading under Asyncify.
 *
 * Phase 0 proved dlopen of a SIDE_MODULE works, but that was WITHOUT Asyncify.
 * Under Asyncify, synchronous dlopen() is itself an implicit sleep on the
 * single global Asyncify.currData (libdylink.js:1249-1256) -- and fiber
 * swapping owns that same global. Emscripten's own test_asyncify_main_module
 * links MAIN_MODULE with Asyncify but does not actually call dlopen, so this
 * combination is genuinely unproven upstream.
 *
 * That matters because apps/codec_thread.c loads codecs from a Rockbox thread,
 * i.e. from inside a fiber. Three variants, in increasing order of what the
 * real port needs:
 *
 *   1. root context  -- dlopen before any fiber exists. Control.
 *   2. inside fiber  -- what codec_thread.c will actually do.
 *   3. async form    -- emscripten_dlopen() with the calling fiber parked,
 *                       completion delivered while the idle fiber sleeps.
 *
 * If (2) passes, load_code-wasm.c is a near-copy of lc-unix.c:28-57.
 * If only (3) passes, it needs an async park instead -- bounded extra work.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <dlfcn.h>

#include <emscripten/fiber.h>
#include <emscripten/stack.h>
#include <emscripten/emscripten.h>

#include "codec_api.h"

#define MAXTHREADS 8
#define WASM_ASYNCIFY_STACK_SIZE 0x4000
#define WORKER_C_STACK_SIZE      0x8000

#define IDLE_C_STACK_SIZE        0x40000
#define IDLE_ASYNCIFY_STACK_SIZE 0x10000

#define CODEC_PATH "/codecs/sine.wasm"
#define ITERATIONS 5

/* ------------------------------------------------------------------ *
 * Fiber engine (same shape as spikes A and B)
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
    bool blocked;
};

static struct thread threads[MAXTHREADS];
static struct thread *running;

static uint8_t asyncify_stacks[MAXTHREADS][WASM_ASYNCIFY_STACK_SIZE]
    __attribute__((aligned(16)));
static bool asyncify_slot_used[MAXTHREADS];
static uint8_t worker_stacks[MAXTHREADS][WORKER_C_STACK_SIZE]
    __attribute__((aligned(16)));

static emscripten_fiber_t *cur_fiber;
static emscripten_fiber_t  idle_fiber;
static emscripten_fiber_t *idle_return;
static unsigned            idle_sleep_ms;
static uint8_t idle_c_stack[IDLE_C_STACK_SIZE]        __attribute__((aligned(16)));
static uint8_t idle_a_stack[IDLE_ASYNCIFY_STACK_SIZE] __attribute__((aligned(16)));

/* Where does a browser/node callback land? Recording this validates the claim
 * that callbacks arrive on the idle fiber's big stack rather than on some
 * thread's small one. */
static bool callback_on_idle_stack;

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

static void idle_fiber_main(void *arg)
{
    (void)arg;
    for (;;)
    {
        emscripten_sleep(idle_sleep_ms);
        emscripten_fiber_t *back = idle_return;
        cur_fiber = back;
        emscripten_fiber_swap(&idle_fiber, back);
    }
}

static void wasm_visit_browser(unsigned ms)
{
    idle_sleep_ms = ms;
    idle_return   = cur_fiber;
    cur_fiber     = &idle_fiber;
    emscripten_fiber_swap(idle_return, &idle_fiber);
}

static bool on_idle_stack(void)
{
    uintptr_t sp = (uintptr_t)emscripten_stack_get_current();
    return sp >= (uintptr_t)idle_c_stack
        && sp < (uintptr_t)idle_c_stack + sizeof(idle_c_stack);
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
}

static void start_thread(void *arg)
{
    struct regs *r = (struct regs *)arg;
    r->entry();
    thread_exit();
}

static inline void store_context(void *addr)
{
    ((struct regs *)addr)->sp = (uintptr_t)emscripten_stack_get_current();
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
        /* everything blocked: idle, which is what lets async callbacks run */
        wasm_visit_browser(1);
        next = pick_next(cur);
        if (!next)
            next = cur;
    }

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
 * The load_code shape, exactly as firmware/target/hosted/lc-unix.c:28-57
 * ------------------------------------------------------------------ */
int host_add(int a, int b) { return a + b; }

static int use_codec(void *handle, const char *who)
{
    struct codec_header *hdr = dlsym(handle, "__header");
    if (!hdr)
        hdr = dlsym(handle, "___header");

    if (!hdr)
    {
        printf("  [%s] no __header symbol\n", who);
        return -1;
    }
    if (hdr->lc_hdr.magic != CODEC_MAGIC)
    {
        printf("  [%s] bad magic 0x%08lx\n", who, hdr->lc_hdr.magic);
        return -1;
    }

    short pcm[8];
    int n = hdr->decode(pcm, 8);
    int sum = hdr->sum_via_host(20, 22);

    if (n != 8 || sum != 42)
    {
        printf("  [%s] bad results n=%d sum=%d\n", who, n, sum);
        return -1;
    }
    return 0;
}

/* ---- variant 1: root context ---- */
static int variant_root(void)
{
    printf("variant 1: dlopen from the root context (no fibers yet)\n");

    void *h = dlopen(CODEC_PATH, RTLD_NOW | RTLD_LOCAL);
    if (!h)
    {
        printf("  dlopen failed: %s\nvariant 1: FAIL\n", dlerror());
        return -1;
    }
    int rc = use_codec(h, "root");
    dlclose(h);
    printf("variant 1: %s\n", rc == 0 ? "PASS" : "FAIL");
    return rc;
}

/* ---- variant 2: synchronous dlopen from inside a fiber ---- */
static int variant2_rc = -99;

static void codec_fiber(void)
{
    int ok = 0;

    for (int i = 0; i < ITERATIONS; i++)
    {
        void *h = dlopen(CODEC_PATH, RTLD_NOW | RTLD_LOCAL);
        if (!h)
        {
            printf("  [fiber] dlopen failed on iter %d: %s\n", i, dlerror());
            variant2_rc = -1;
            return;
        }
        if (use_codec(h, "fiber") != 0)
        {
            variant2_rc = -1;
            dlclose(h);
            return;
        }
        dlclose(h);
        ok++;

        switch_thread();   /* interleave with the other fiber */
    }

    printf("  [fiber] %d/%d load-decode-close cycles ok\n", ok, ITERATIONS);
    variant2_rc = (ok == ITERATIONS) ? 0 : -1;
}

/* a second fiber running concurrently, to make sure the dlopen unwind does not
 * disturb an unrelated fiber's saved state */
static unsigned long peer_iterations;
static bool peer_should_exit;
static unsigned long peer_mismatches;

static void peer_fiber(void)
{
    while (!peer_should_exit)
    {
        volatile unsigned char pat[32];
        for (int i = 0; i < 32; i++)
            pat[i] = (unsigned char)(0x5A + i);

        switch_thread();

        for (int i = 0; i < 32; i++)
            if (pat[i] != (unsigned char)(0x5A + i))
                peer_mismatches++;

        peer_iterations++;
    }
}

/* ---- variant 3: async dlopen with the fiber parked ---- */
static struct thread *parked_thread;
static void *async_handle;
static bool async_done;
static bool async_failed;

static void on_dlopen_ok(void *user_data, void *handle)
{
    (void)user_data;
    async_handle = handle;
    async_done = true;
    callback_on_idle_stack = on_idle_stack();
}

static void on_dlopen_err(void *user_data)
{
    (void)user_data;
    async_failed = true;
    async_done = true;
    callback_on_idle_stack = on_idle_stack();
}

static int variant3_rc = -99;

static void async_codec_fiber(void)
{
    async_done = false;
    async_failed = false;
    async_handle = NULL;

    parked_thread = running;

    emscripten_dlopen(CODEC_PATH, RTLD_NOW, NULL, on_dlopen_ok, on_dlopen_err);

    /* Park exactly as a Rockbox thread would: mark blocked and switch away.
     * The completion callback fires while the idle fiber is inside
     * emscripten_sleep(), then unblocks us. */
    int guard = 0;
    while (!async_done && guard++ < 10000)
    {
        running->blocked = true;
        switch_thread();
        running->blocked = false;
    }

    if (!async_done || async_failed || !async_handle)
    {
        printf("  [async] dlopen did not complete (done=%d failed=%d)\n",
               async_done, async_failed);
        variant3_rc = -1;
        return;
    }

    int rc = use_codec(async_handle, "async");
    dlclose(async_handle);
    variant3_rc = rc;
    printf("  [async] completed; callback ran on %s stack\n",
           callback_on_idle_stack ? "the IDLE fiber's" : "some OTHER");
}

/* The parked fiber must be woken by something. Under node/browser the callback
 * fires from the event loop, so a watcher fiber keeps the scheduler turning. */
static void watcher_fiber(void)
{
    int spins = 0;
    while (!async_done && spins++ < 10000)
    {
        if (parked_thread && async_done)
            parked_thread->blocked = false;
        switch_thread();
    }
    if (parked_thread)
        parked_thread->blocked = false;
}

int main(void)
{
    printf("=== rockbox wasm spike C: dlopen under ASYNCIFY ===\n");

    memset(&threads[0], 0, sizeof(threads[0]));
    threads[0].id = 0;
    threads[0].name = "main";
    threads[0].in_use = true;
    init_main_thread(&threads[0].context);
    running = &threads[0];

    int failures = 0;

    /* ---- variant 1 ---- */
    if (variant_root() != 0)
        failures++;

    /* ---- variant 2 ---- */
    printf("\nvariant 2: synchronous dlopen from INSIDE a fiber "
           "(what codec_thread.c does)\n");
    create_thread(codec_fiber, "codec");
    create_thread(peer_fiber, "peer");

    int guard = 0;
    while (variant2_rc == -99 && guard++ < 100000)
        switch_thread();

    peer_should_exit = true;
    guard = 0;
    while (pick_next(running) != running && guard++ < 1000)
        switch_thread();

    printf("  peer fiber: %lu iterations, %lu stack mismatches\n",
           peer_iterations, peer_mismatches);
    printf("variant 2: %s\n",
           (variant2_rc == 0 && peer_mismatches == 0) ? "PASS" : "FAIL");
    if (variant2_rc != 0 || peer_mismatches != 0)
        failures++;

    /* ---- variant 3 ---- */
    printf("\nvariant 3: async emscripten_dlopen with the fiber parked\n");
    create_thread(async_codec_fiber, "async-codec");
    create_thread(watcher_fiber, "watcher");

    guard = 0;
    while (variant3_rc == -99 && guard++ < 100000)
        switch_thread();

    printf("variant 3: %s\n", variant3_rc == 0 ? "PASS" : "FAIL");
    if (variant3_rc != 0)
        failures++;

    printf("\nRESULT: %s\n", failures == 0 ? "PASS" : "FAIL");
    printf("  variant 2 is the one that matters: if it passes, "
           "load_code-wasm.c is a near-copy of lc-unix.c\n");
    return failures == 0 ? 0 : 1;
}
