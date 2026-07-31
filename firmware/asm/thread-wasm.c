/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * WebAssembly (Emscripten) threading support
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

/* Cooperative green threads on emscripten fibers, in the same shape as the
 * Win32 fiber backend (thread-win32.c). WebAssembly has no addressable
 * registers or stack pointer, so neither the sigaltstack/setjmp trick nor
 * hand-written context switching has an analogue here; emscripten's fiber API
 * (built on Asyncify) is the only stack-switching primitive available.
 *
 * Deliberately single-threaded: no pthreads, no Web Workers, and therefore no
 * SharedArrayBuffer and no cross-origin-isolation requirement for hosting.
 * Nothing is lost by this -- the SDL-threads backend serialises every Rockbox
 * thread behind one mutex anyway.
 *
 * Two things differ from every other backend and are worth reading before
 * touching this file:
 *
 * 1. Each thread needs TWO stacks. The C stack is the Rockbox-supplied buffer.
 *    The asyncify stack -- where the unwind spills live frames -- comes from a
 *    separate pool, because it cannot live inside the Rockbox buffer without
 *    breaking the DEADBEEF canary check in switch_thread() or corrupting
 *    stack_usage()'s scan.
 *
 * 2. store_context() yields to the browser. A browser tab must not be blocked
 *    indefinitely, and Rockbox only reaches core_sleep() when nothing at all is
 *    runnable -- which never happens during playback, since the codec thread is
 *    always ready. store_context() runs on every switch and is the moral
 *    equivalent of a tick ISR on a native target, so that is where the tick is
 *    advanced and where the browser is given a slice.
 */

#include <emscripten/fiber.h>
#include <emscripten/stack.h>
#include <emscripten/emscripten.h>
#include "system.h"

/* Provided by firmware/target/hosted/wasm/kernel-wasm.c */
extern void wasm_tick_catchup(void);
extern void wasm_visit_browser(unsigned int ms);
extern void wasm_fiber_pool_init(void);
extern void *wasm_alloc_asyncify_stack(void);
extern void wasm_free_asyncify_stack(void *stack);
extern emscripten_fiber_t *wasm_cur_fiber;
extern double wasm_last_browser_ms;
extern int wasm_irq_level;

#define INIT_MAIN_THREAD

#define THREAD_STARTUP_INIT(core, thread, function) \
    ({ (thread)->context.stack_size = (thread)->stack_size, \
       (thread)->context.stack = (uintptr_t)(thread)->stack; \
       (thread)->context.start = function; })

static void init_main_thread(void *addr)
{
    struct regs *context = (struct regs *)addr;

    wasm_fiber_pool_init();

    /* Like the SDL and CTRU backends, the main thread's stack is not ours to
     * describe: report zero so the stack-overflow check in switch_thread()
     * stays quiet (its buffer was never DEADBEEF-filled). */
    context->stack_size = 0;
    context->start = NULL;
    context->uc = wasm_alloc_asyncify_stack();

    emscripten_fiber_init_from_current_context(&context->fiber, context->uc,
                                               WASM_ASYNCIFY_STACK_SIZE);
    wasm_cur_fiber = &context->fiber;
}

static void start_thread(void *arg)
{
    struct regs *context = (struct regs *)arg;

    context->entry();

    /* Release the pool slot before the final switch away. Safe for the same
     * reason the equivalent in thread-unix.c is: nothing else runs between
     * here and the swap inside thread_exit(). */
    wasm_free_asyncify_stack(context->uc);
    context->uc = NULL;

    /* go out if thread function returns. Must never return from a fiber entry
     * point -- emscripten ends the whole program if one does. */
    thread_exit();
}

static inline void store_context(void *addr)
{
    struct regs *context = (struct regs *)addr;

    /* Keep sp meaningful for the debug menu's stack reporting. This reads the
     * __stack_pointer global, so it is nearly free, and it is more accurate
     * than fiber.stack_ptr (which is one switch stale at this point). */
    context->sp = (uintptr_t)emscripten_stack_get_current();

    /* Nothing to save: emscripten fibers continue after the swap, and
     * load_context() finds the outgoing fiber in wasm_cur_fiber.
     *
     * The rest is this backend's obligation to the browser -- see the comment
     * at the top of the file. */
    wasm_tick_catchup();

    /* Same reasoning as the tick: do not hand control to the browser while
     * Rockbox believes interrupts are masked. Critical sections are short, and
     * the next switch picks the slice up. */
    if (wasm_irq_level == 0
        && emscripten_get_now() - wasm_last_browser_ms >= WASM_BROWSER_SLICE_MS)
        wasm_visit_browser(0);
}

/*
 * Load context and run it
 *
 * Resume execution from the last load_context call for the thread
 */
static inline void load_context(const void *addr)
{
    struct regs *context = (struct regs *)addr;

    if (UNLIKELY(context->start))
    {   /* need setup before switching to it */
        context->entry = context->start;
        context->uc = wasm_alloc_asyncify_stack();
        emscripten_fiber_init(&context->fiber, start_thread, context,
                              (void *)context->stack, context->stack_size,
                              context->uc, WASM_ASYNCIFY_STACK_SIZE);
        context->start = NULL;
    }

    /* emscripten_fiber_swap() needs both ends, but Rockbox hands us the
     * outgoing context in store_context() and the incoming one here. Tracking
     * the fiber we are *running on* solves that without stashing a pointer in
     * store_context(): that would go stale on thread_exit(), which sets
     * running = NULL precisely so store_context() is skipped. */
    emscripten_fiber_t *from = wasm_cur_fiber;
    wasm_cur_fiber = &context->fiber;
    emscripten_fiber_swap(from, &context->fiber);
    /* resumed later; wasm_cur_fiber already points back at us */
}
