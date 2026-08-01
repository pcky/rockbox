/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Kernel support for the WebAssembly target: tick, idle, and the fiber
 * plumbing shared with firmware/asm/thread-wasm.c
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/

#include <emscripten/fiber.h>
#include <emscripten/stack.h>
#include <emscripten/emscripten.h>

#include "config.h"
#include "system.h"
#include "kernel.h"
#include "thread.h"
#include "panic.h"

/* ------------------------------------------------------------------------
 * Asyncify stack pool
 *
 * One slot per thread, allocated on first switch and released on exit. Kept
 * out of the Rockbox stack buffer on purpose: that buffer is DEADBEEF-filled
 * by create_thread() and canary-checked on every switch, and it is scanned by
 * stack_usage() -- putting the asyncify stack inside it would either trip the
 * canary or permanently skew the usage figures.
 * ------------------------------------------------------------------------ */
static uint8_t asyncify_stacks[MAXTHREADS][WASM_ASYNCIFY_STACK_SIZE]
    __attribute__((aligned(16)));
static bool asyncify_slot_used[MAXTHREADS];

void wasm_fiber_pool_init(void);
void *wasm_alloc_asyncify_stack(void);
void wasm_free_asyncify_stack(void *stack);

void *wasm_alloc_asyncify_stack(void)
{
    for (unsigned i = 0; i < MAXTHREADS; i++)
    {
        if (!asyncify_slot_used[i])
        {
            asyncify_slot_used[i] = true;
            return asyncify_stacks[i];
        }
    }

    panicf("wasm: out of asyncify stacks");
    return NULL;
}

void wasm_free_asyncify_stack(void *stack)
{
    if (!stack)
        return;

    size_t i = ((uint8_t (*)[WASM_ASYNCIFY_STACK_SIZE])stack) - asyncify_stacks;
    if (i < MAXTHREADS)
        asyncify_slot_used[i] = false;
}

/* Report the deepest asyncify usage of a suspended fiber, for the debug menu.
 * A fiber cannot measure itself: the unwind advances stack_ptr and the rewind
 * consumes it again, so a running thread always reads zero. */
size_t wasm_asyncify_usage(const void *ctx_fiber, const void *asyncify_stack)
{
    const emscripten_fiber_t *f = (const emscripten_fiber_t *)ctx_fiber;

    if (!f || !asyncify_stack)
        return 0;

    size_t used = (size_t)((const uint8_t *)f->asyncify_data.stack_ptr
                           - (const uint8_t *)asyncify_stack);

    return (used <= WASM_ASYNCIFY_STACK_SIZE) ? used : 0;
}

/* ------------------------------------------------------------------------
 * The idle fiber and the trip out to the browser
 *
 * Every visit to the browser happens on this one fiber rather than on whichever
 * Rockbox thread happened to be running. While the stack is unwound, the wasm
 * __stack_pointer still points into the suspended fiber, so any callback that
 * re-enters wasm during that window pushes frames there -- and a Rockbox thread
 * stack is only DEFAULT_STACK_SIZE. Concentrating the trip on one generously
 * sized fiber is the same idea as an interrupt stack on real hardware.
 * ------------------------------------------------------------------------ */
#define WASM_IDLE_C_STACK_SIZE        0x40000  /* 256 KiB */
#define WASM_IDLE_ASYNCIFY_STACK_SIZE 0x10000  /*  64 KiB */

emscripten_fiber_t *wasm_cur_fiber;   /* fiber this call stack runs on */
double wasm_last_browser_ms;

static emscripten_fiber_t  idle_fiber;
static emscripten_fiber_t *idle_return;
static unsigned int        idle_sleep_ms;
static bool                idle_ready;

static uint8_t idle_c_stack[WASM_IDLE_C_STACK_SIZE]
    __attribute__((aligned(16)));
static uint8_t idle_a_stack[WASM_IDLE_ASYNCIFY_STACK_SIZE]
    __attribute__((aligned(16)));

static void idle_fiber_main(void *arg)
{
    (void)arg;

    for (;;)
    {
        /* Unwinds the whole wasm stack out to JS. The browser services
         * rendering, audio, input and timers right here, then rewinds us. */
        emscripten_sleep(idle_sleep_ms);

        emscripten_fiber_t *back = idle_return;
        wasm_cur_fiber = back;
        emscripten_fiber_swap(&idle_fiber, back);
    }
    /* never returns: a fiber entry that returns ends the whole program */
}

void wasm_fiber_pool_init(void)
{
    for (unsigned i = 0; i < MAXTHREADS; i++)
        asyncify_slot_used[i] = false;

    emscripten_fiber_init(&idle_fiber, idle_fiber_main, NULL,
                          idle_c_stack, sizeof(idle_c_stack),
                          idle_a_stack, sizeof(idle_a_stack));
    idle_ready = true;

    wasm_last_browser_ms = emscripten_get_now();
}

void wasm_visit_browser(unsigned int ms)
{
    if (!idle_ready || wasm_cur_fiber == &idle_fiber)
        return;

    idle_sleep_ms = ms;
    idle_return = wasm_cur_fiber;
    wasm_cur_fiber = &idle_fiber;

    emscripten_fiber_swap(idle_return, &idle_fiber);

    wasm_last_browser_ms = emscripten_get_now();
}

/* ------------------------------------------------------------------------
 * Tick
 *
 * No timer thread and no signals are available, so the tick is polled from the
 * yield point instead, catching up on however many ticks have elapsed. Same
 * shape as the SDL backend's catch-up loop; call_tick_tasks() advances
 * current_tick itself, which is what terminates the loop.
 * ------------------------------------------------------------------------ */
static double tick_epoch_ms;
static bool tick_running;

/* Interrupt nesting level, manipulated by the inline helpers in
 * system-wasm.h. Non-zero means Rockbox is inside a section it believes an
 * interrupt cannot touch. */
int wasm_irq_level;

/* A gap between calls far past any real switch interval -- normal switches
 * run thousands of times a second, and even a slice ceded to the browser
 * (WASM_BROWSER_SLICE_MS) is single-digit milliseconds -- means the JS main
 * thread itself was stalled rather than that ticks were simply due. iOS
 * Safari in particular can suspend a backgrounded tab's timers outright, for
 * an arbitrary duration; ScriptProcessorNode audio callbacks live on that
 * same main thread, so nothing was actually playing during the gap either.
 * Anything over this counts as a stall, not a long-running foreground task. */
#define WASM_STALL_GAP_MS 500

void wasm_tick_catchup(void)
{
    static bool in_tick;
    static double last_seen_ms;

    if (!tick_running)
        return;

    /* Masked, or already inside a tick task. Ticks are derived from wall-clock
     * time, so nothing is lost -- the next unmasked call catches up. */
    if (wasm_irq_level > 0 || in_tick)
        return;

    double now_ms = emscripten_get_now();

    /* Push the epoch forward by the stall's length, so the catch-up below
     * advances by only the tick or two a normal switch interval would have
     * produced anyway. Without this, a background stall would otherwise
     * replay potentially thousands of missed ticks in the tight loop below,
     * back to back with no browser trip between them -- and every tick task
     * would believe that much real playback time had actually elapsed while
     * nothing was serviced, rather than that it simply did not happen. */
    if (last_seen_ms > 0)
    {
        double gap = now_ms - last_seen_ms;
        if (gap > WASM_STALL_GAP_MS)
            tick_epoch_ms += gap - (1000.0 / HZ);
    }
    last_seen_ms = now_ms;

    long new_tick = (long)((now_ms - tick_epoch_ms) / (1000 / HZ));

    if (new_tick == current_tick)
        return;

    in_tick = true;
    while (new_tick != current_tick)
        call_tick_tasks();
    in_tick = false;
}

void tick_start(unsigned int interval_in_ms)
{
    (void)interval_in_ms;   /* HZ is fixed; catch-up derives ticks from wall time */

    tick_epoch_ms = emscripten_get_now();
    tick_running = true;
}

/* core_sleep() in system-hosted.h calls this when nothing is runnable. */
void wait_for_interrupt(void)
{
    wasm_visit_browser(1);
    wasm_tick_catchup();
}

/* Nothing to signal: the sleep above simply ends. */
void interrupt(void)
{
}

/* ------------------------------------------------------------------------
 * General-purpose timer API
 *
 * Driven off the same tick catch-up rather than a separate timer source: with
 * no preemption there is nothing to be gained from finer granularity than the
 * point where threads actually switch.
 * ------------------------------------------------------------------------ */
static void (*timer_callback)(void);
static long timer_period_ticks;
static long timer_next_tick;

static void timer_poll(void)
{
    if (timer_callback && timer_period_ticks > 0
        && TIME_AFTER(current_tick, timer_next_tick))
    {
        timer_next_tick = current_tick + timer_period_ticks;
        timer_callback();
    }
}

bool timer_register(int reg_prio, void (*unregister_callback)(void),
                    long cycles, void (*timer_callback_fn)(void)
                    IF_COP(, int core))
{
    (void)reg_prio; (void)unregister_callback;
    IF_COP((void)core;)

    if (!timer_callback_fn || cycles <= 0)
        return false;

    /* cycles are in TIMER_FREQ units; convert to whole ticks, minimum one. */
    timer_period_ticks = cycles / (TIMER_FREQ / HZ);
    if (timer_period_ticks < 1)
        timer_period_ticks = 1;

    timer_callback = timer_callback_fn;
    timer_next_tick = current_tick + timer_period_ticks;

    tick_add_task(timer_poll);
    return true;
}

bool timer_set_period(long cycles)
{
    if (cycles <= 0)
        return false;

    timer_period_ticks = cycles / (TIMER_FREQ / HZ);
    if (timer_period_ticks < 1)
        timer_period_ticks = 1;

    return true;
}

void timer_unregister(void)
{
    tick_remove_task(timer_poll);
    timer_callback = NULL;
    timer_period_ticks = 0;
}
