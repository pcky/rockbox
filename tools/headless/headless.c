#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#include "thread.h"
#include "tick.h"

extern void init_threads(void);
extern void init_queues(void);
extern void init_tick(void);

/* Synthetic main thread stack descriptor (hosted style). */
uintptr_t *stackbegin;
uintptr_t *stackend;

/* Required by system.h */
long cpu_frequency = CPU_FREQ;

static uintptr_t worker_stack[DEFAULT_STACK_SIZE / sizeof(uintptr_t)];

static void tick_logger(void)
{
    long tick = current_tick;
    if (tick > 0 && (tick % 100) == 0)
    {
        printf("headlessapp: tick=%ld (100 tick interval)\n", tick);
        fflush(stdout);
    }
}

static void headless_worker(void)
{
    printf("headlessapp: worker thread is alive (tick=%ld)\n", current_tick);
    fflush(stdout);

    while (1)
        sleep(HZ);
}

int main(void)
{
    int *s;
    stackbegin = stackend = (uintptr_t *)&s;

    printf("headlessapp: initializing kernel\n");
    fflush(stdout);

    init_threads();
    init_queues();
    init_tick();
    tick_add_task(tick_logger);

    if (create_thread(headless_worker, worker_stack, sizeof(worker_stack), 0,
                      "headless-worker", PRIORITY_USER_INTERFACE) == 0)
    {
        fprintf(stderr, "headlessapp: create_thread failed\n");
        return 1;
    }

    while (1)
        sleep(HZ);
}
