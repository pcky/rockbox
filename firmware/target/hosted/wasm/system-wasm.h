/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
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

#ifndef __SYSTEM_WASM_H__
#define __SYSTEM_WASM_H__

/* Interrupt emulation.
 *
 * Unlike the other hosted targets these cannot be no-ops. Tick tasks run from
 * wasm_tick_catchup(), which is called out of store_context() -- that is, from
 * inside switch_thread(), between saving the outgoing thread and loading the
 * incoming one. That is the same position a tick ISR occupies on a native
 * target, and Rockbox guards its queue and run-queue operations against
 * exactly that with disable_irq()/enable_irq().
 *
 * With no-op macros those guards do nothing, and a tick task that calls
 * queue_post() can modify the run queue mid-switch. The visible symptom is
 * subtle and delayed: buffering stops handing data to codecs after the first
 * track, so every subsequent codec_run() fails on its first request_buffer().
 *
 * Deferring is safe because wasm_tick_catchup() derives the tick count from
 * wall-clock time, so ticks missed while masked are made up on the next call
 * rather than lost.
 */

/* 0 = interrupts enabled, non-zero = masked.
 *
 * This is a flag, NOT a nesting counter. On real hardware disable_irq() and
 * enable_irq() set and clear a bit, so callers are free to disable twice and
 * enable once; only disable_irq_save()/restore_irq() nest, and they do it by
 * saving the previous value rather than counting. Implementing these as a
 * counter deadlocks the boot: init issues several unmatched disable_irq()
 * calls, the count never returns to zero, and the tick never runs again. */
extern int wasm_irq_level;

static inline void disable_irq(void)
{
    wasm_irq_level = 1;
}

static inline void enable_irq(void)
{
    wasm_irq_level = 0;
}

static inline int disable_irq_save(void)
{
    int level = wasm_irq_level;
    wasm_irq_level = 1;
    return level;
}

static inline void restore_irq(int level)
{
    wasm_irq_level = level;
}

void wait_for_interrupt(void);
void interrupt(void);

#endif /* __SYSTEM_WASM_H__ */
