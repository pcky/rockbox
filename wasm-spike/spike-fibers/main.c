/* Spike A: prove emscripten fibers can back Rockbox's store_context /
 * load_context contract.
 *
 * This is a standalone copy of the intended firmware/asm/thread-wasm.c, with a
 * ~40-line round-robin scheduler standing in for firmware/kernel/thread.c. It
 * deliberately reproduces the real structure rather than testing fibers
 * generically:
 *
 *   - the same struct regs shape (firmware/asm/thread.h:30-37, plus the two
 *     fields wasm needs)
 *   - the same store_context/load_context split, where the switch primitive
 *     needs BOTH contexts but Rockbox hands them over one at a time
 *   - the same one-way exit path, where thread_exit() sets running = NULL so
 *     store_context is skipped entirely (firmware/kernel/thread.c:1023,1312)
 *   - the same lazy fiber creation on first switch (thread-win32.c:64-75)
 *
 * What it is hunting: emscripten_fiber_swap records Asyncify.exportCallStack[0]
 * as the rewind entry, but a freshly-entered fiber is entered via a raw dynCall
 * rather than an instrumented export wrapper, so that stack may be empty and
 * trip assert(bottomOfCallStack). Build with -sASSERTIONS=2 to catch it.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include <emscripten/fiber.h>
#include <emscripten/stack.h>
#include <emscripten/emscripten.h>

#define MAXTHREADS 16
#define NUM_WORKERS 8

/* Sized as the plan proposes for the real backend. */
#define WASM_ASYNCIFY_STACK_SIZE 0x4000  /* 16 KiB */
#define WORKER_C_STACK_SIZE      0x4000  /* 16 KiB, = DEFAULT_STACK_SIZE */

/* ------------------------------------------------------------------ *
 * struct regs -- first five members byte-identical to
 * firmware/asm/thread.h:30-37 so create_thread()'s context.sp write and
 * THREAD_STARTUP_INIT keep working unchanged.
 * ------------------------------------------------------------------ */
struct regs
{
    void (*start)(void);
    void *uc;            /* -> this thread's asyncify stack (pool slot) */
    uintptr_t sp;
    size_t stack_size;
    uintptr_t stack;
    void (*entry)(void); /* saved copy of start, read by start_thread() */
    emscripten_fiber_t fiber;
};

struct thread
{
    struct regs context;
    const char *name;
    int id;
    bool in_use;
    bool exited;
    bool should_exit;
    unsigned char magic;
    unsigned long iterations;
    size_t max_asyncify;   /* high-water, bytes */
};

static struct thread threads[MAXTHREADS];
static struct thread *running;

static unsigned long total_switches;
static unsigned long mismatches;
static size_t global_max_asyncify;

/* ------------------------------------------------------------------ *
 * Asyncify stack pool.
 *
 * Kept separate from the C stack on purpose: the real backend cannot carve
 * these out of the Rockbox-supplied buffer without breaking the DEADBEEF
 * canary (thread.c:1029) or corrupting stack_usage() (thread-common.c:239).
 * ------------------------------------------------------------------ */
static uint8_t asyncify_stacks[MAXTHREADS][WASM_ASYNCIFY_STACK_SIZE]
    __attribute__((aligned(16)));
static bool asyncify_slot_used[MAXTHREADS];

/* C stacks: statically allocated caller-side, as Rockbox does. */
static uint8_t worker_stacks[MAXTHREADS][WORKER_C_STACK_SIZE]
    __attribute__((aligned(16)));

static void *alloc_asyncify_stack(int *slot_out)
{
    for (int i = 0; i < MAXTHREADS; i++)
    {
        if (!asyncify_slot_used[i])
        {
            asyncify_slot_used[i] = true;
            if (slot_out)
                *slot_out = i;
            return asyncify_stacks[i];
        }
    }
    fprintf(stderr, "FATAL: out of asyncify stacks\n");
    abort();
}

static void free_asyncify_stack(void *p)
{
    int i = (int)(((uint8_t (*)[WASM_ASYNCIFY_STACK_SIZE])p) - asyncify_stacks);
    asyncify_slot_used[i] = false;
}

static int asyncify_slots_in_use(void)
{
    int n = 0;
    for (int i = 0; i < MAXTHREADS; i++)
        if (asyncify_slot_used[i])
            n++;
    return n;
}

/* ------------------------------------------------------------------ *
 * The backend proper -- this is what becomes thread-wasm.c
 * ------------------------------------------------------------------ */
static emscripten_fiber_t *cur_fiber;  /* fiber this call stack runs on */

static void thread_exit(void);

#define THREAD_STARTUP_INIT(thread, function) \
    ({ (thread)->context.stack_size = WORKER_C_STACK_SIZE, \
       (thread)->context.stack = (uintptr_t)worker_stacks[(thread)->id]; \
       (thread)->context.start = function; })

static void init_main_thread(void *addr)
{
    struct regs *r = (struct regs *)addr;

    r->start      = NULL;
    r->stack_size = 0;
    r->uc         = alloc_asyncify_stack(NULL);
    emscripten_fiber_init_from_current_context(&r->fiber, r->uc,
                                               WASM_ASYNCIFY_STACK_SIZE);
    cur_fiber = &r->fiber;
}

static void start_thread(void *arg)
{
    struct regs *r = (struct regs *)arg;

    r->entry();

    /* Release the pool slot before the final swap. Safe for the same reason
     * thread-unix.c:250 is: nothing else runs between here and the swap. */
    free_asyncify_stack(r->uc);
    thread_exit();  /* never returns */
}

static inline void store_context(void *addr)
{
    struct regs *r = (struct regs *)addr;

    /* Keep sp meaningful for thread_get_debug_info() (thread-common.c:311).
     * Reads the __stack_pointer global, so essentially free -- and more
     * accurate than fiber.stack_ptr, which is one switch stale here. */
    r->sp = (uintptr_t)emscripten_stack_get_current();

    /* No context save: emscripten fibers resume after the swap, and
     * load_context() finds the outgoing fiber in cur_fiber. Same as
     * thread-win32.c:44-48. */
}

static inline void load_context(const void *addr)
{
    struct regs *r = (struct regs *)addr;

    if (r->start)
    {   /* first switch to this thread: build its fiber */
        r->entry = r->start;
        r->uc    = alloc_asyncify_stack(NULL);
        emscripten_fiber_init(&r->fiber, start_thread, r,
                              (void *)r->stack, r->stack_size,
                              r->uc, WASM_ASYNCIFY_STACK_SIZE);
        r->start = NULL;
    }

    emscripten_fiber_t *from = cur_fiber;
    cur_fiber = &r->fiber;
    emscripten_fiber_swap(from, &r->fiber);
    /* resumed later; cur_fiber already points at us */
}

/* ------------------------------------------------------------------ *
 * Mini scheduler -- stands in for firmware/kernel/thread.c
 * ------------------------------------------------------------------ */
static void sample_asyncify_highwater(void);

static struct thread *pick_next(struct thread *cur)
{
    int start = cur ? cur->id : 0;

    for (int n = 1; n <= MAXTHREADS; n++)
    {
        struct thread *t = &threads[(start + n) % MAXTHREADS];
        if (t->in_use && !t->exited)
            return t;
    }
    return NULL;
}

static void switch_thread(void)
{
    struct thread *cur = running;

    /* Mirrors thread.c:1017-1026: no context stored when running == NULL,
     * which is how thread_exit() gets a one-way switch. */
    if (cur)
        store_context(&cur->context);

    struct thread *next = pick_next(cur);
    if (!next)
    {
        fprintf(stderr, "FATAL: no runnable thread\n");
        abort();
    }

    /* Cheap enough at 1-in-64, and every thread gets sampled while suspended. */
    if ((total_switches & 63) == 0)
        sample_asyncify_highwater();

    total_switches++;
    running = next;
    load_context(&next->context);
}

static void thread_exit(void)
{
    struct thread *t = running;

    t->exited = true;
    t->in_use = false;
    running = NULL;      /* one-way: switch_thread() skips store_context */
    switch_thread();
    __builtin_unreachable();
}

static int create_thread(void (*function)(void), const char *name,
                         unsigned char magic)
{
    for (int i = 0; i < MAXTHREADS; i++)
    {
        struct thread *t = &threads[i];
        if (t->in_use)
            continue;

        memset(t, 0, sizeof(*t));
        t->id = i;
        t->name = name;
        t->magic = magic;
        t->in_use = true;
        THREAD_STARTUP_INIT(t, function);
        return i;
    }
    return -1;
}

/* ------------------------------------------------------------------ *
 * Workload: recurse to a given depth, stamp a pattern into a stack local,
 * switch away, and verify the pattern survived the round trip.
 * ------------------------------------------------------------------ */
static int g_depth = 4;

/* Asyncify usage is only observable while a fiber is SUSPENDED: the unwind
 * advances stack_ptr as it saves frames, and the rewind consumes them and puts
 * it back at base. So a fiber cannot measure itself -- reading stack_ptr just
 * after being resumed always yields base, i.e. zero. Sample every *other*
 * thread instead, from whichever thread is currently running. */
static void sample_asyncify_highwater(void)
{
    for (int i = 0; i < MAXTHREADS; i++)
    {
        struct thread *t = &threads[i];

        if (!t->in_use || t->exited || t == running || !t->context.uc)
            continue;
        if (t->context.start)   /* fiber not created yet */
            continue;

        size_t used = (size_t)((uint8_t *)t->context.fiber.asyncify_data.stack_ptr
                               - (uint8_t *)t->context.uc);

        /* Guard against reading a fiber that has never been entered. */
        if (used > WASM_ASYNCIFY_STACK_SIZE)
            continue;

        if (used > t->max_asyncify)
            t->max_asyncify = used;
        if (used > global_max_asyncify)
            global_max_asyncify = used;
    }
}

static __attribute__((noinline)) int leaf(struct thread *t)
{
    volatile unsigned char pat[64];

    for (int i = 0; i < 64; i++)
        pat[i] = (unsigned char)(t->magic + i);

    switch_thread();

    /* We are back. Did our stack survive being suspended and resumed? */
    int bad = 0;
    for (int i = 0; i < 64; i++)
        if (pat[i] != (unsigned char)(t->magic + i))
            bad++;

    return bad;
}

static __attribute__((noinline)) int recurse(struct thread *t, int depth)
{
    volatile int marker = depth;   /* force a real frame, defeat TCO */
    int rc;

    if (depth > 0)
        rc = recurse(t, depth - 1);
    else
        rc = leaf(t);

    return rc + (marker - depth);  /* uses marker; adds 0 */
}

static void worker_main(void)
{
    struct thread *self = running;

    while (!self->should_exit)
    {
        int bad = recurse(self, g_depth);
        if (bad)
            mismatches += bad;
        self->iterations++;
        self = running;   /* re-read: same thread, but keeps it honest */
    }
    /* returning hands control to start_thread(), which calls thread_exit() */
}

/* ------------------------------------------------------------------ *
 * Test phases
 * ------------------------------------------------------------------ */
static double now_ms(void) { return emscripten_get_now(); }

static void run_switch_test(int depth, unsigned long budget)
{
    g_depth = depth;
    total_switches = 0;
    mismatches = 0;

    for (int i = 0; i < NUM_WORKERS; i++)
    {
        char *name = "worker";
        int id = create_thread(worker_main, name, (unsigned char)(0x10 * (i + 1)));
        if (id < 0)
        {
            printf("FATAL: create_thread failed\n");
            return;
        }
    }

    double t0 = now_ms();
    while (total_switches < budget)
        switch_thread();
    double elapsed = now_ms() - t0;

    /* Wind the workers down. */
    for (int i = 0; i < MAXTHREADS; i++)
        if (threads[i].in_use && threads[i].id != running->id)
            threads[i].should_exit = true;

    int guard = 0;
    while (pick_next(running) != running && guard++ < 1000)
        switch_thread();

    double ns_per_switch = (elapsed * 1e6) / (double)total_switches;

    printf("SWITCHES depth=%-3d n=%-7lu mismatch=%-3lu  %8.0f ns/switch  "
           "(%.0f ms total)\n",
           depth, total_switches, mismatches, ns_per_switch, elapsed);
}

static void run_exit_reuse_test(void)
{
    g_depth = 8;
    mismatches = 0;
    total_switches = 0;

    int before = asyncify_slots_in_use();

    /* Four threads that exit on their own. */
    for (int i = 0; i < 4; i++)
        create_thread(worker_main, "shortlived", (unsigned char)(0xA0 + i));

    /* Let them run, then ask them to leave. */
    for (int i = 0; i < 200; i++)
        switch_thread();

    for (int i = 0; i < MAXTHREADS; i++)
        if (threads[i].in_use && threads[i].id != running->id)
            threads[i].should_exit = true;

    int guard = 0;
    while (pick_next(running) != running && guard++ < 1000)
        switch_thread();

    int after_exit = asyncify_slots_in_use();

    /* Now create four more; they must reuse the freed pool slots. */
    for (int i = 0; i < 4; i++)
        create_thread(worker_main, "reused", (unsigned char)(0xB0 + i));

    while (total_switches < 10000)
        switch_thread();

    for (int i = 0; i < MAXTHREADS; i++)
        if (threads[i].in_use && threads[i].id != running->id)
            threads[i].should_exit = true;

    guard = 0;
    while (pick_next(running) != running && guard++ < 1000)
        switch_thread();

    printf("EXIT/REUSE slots before=%d after_exit=%d final=%d  "
           "n=%lu mismatch=%lu\n",
           before, after_exit, asyncify_slots_in_use(),
           total_switches, mismatches);

    if (after_exit != before)
        printf("  WARNING: pool slots not released on exit\n");
}

int main(void)
{
    printf("=== rockbox wasm spike A: fiber context-switch contract ===\n");

    /* Thread 0 is main, as in Rockbox (thread.c:1552). */
    memset(&threads[0], 0, sizeof(threads[0]));
    threads[0].id = 0;
    threads[0].name = "main";
    threads[0].in_use = true;
    threads[0].magic = 0x01;
    init_main_thread(&threads[0].context);
    running = &threads[0];

    printf("main fiber initialised, %d asyncify slot(s) in use\n",
           asyncify_slots_in_use());

    unsigned long total_mismatches = 0;

    run_switch_test(4,  100000); total_mismatches += mismatches;
    run_switch_test(20, 100000); total_mismatches += mismatches;
    run_switch_test(60, 100000); total_mismatches += mismatches;

    run_exit_reuse_test(); total_mismatches += mismatches;

    printf("ASYNCIFY high-water: max=%zu bytes of %d (%.1f%%)\n",
           global_max_asyncify, WASM_ASYNCIFY_STACK_SIZE,
           100.0 * global_max_asyncify / WASM_ASYNCIFY_STACK_SIZE);

    printf("RESULT: %s\n", total_mismatches == 0 ? "PASS" : "FAIL");
    return total_mismatches == 0 ? 0 : 1;
}
