/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * System glue for the WebAssembly target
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

#include <stdlib.h>
#include <emscripten/emscripten.h>
#include <emscripten/stack.h>

#include "config.h"
#include "system.h"
#include "panic.h"

/* thread-internal.h reads these to describe the main thread's stack. Unlike a
 * native target they do not come from a linker script; the values are only
 * used for reporting, and the main thread's stack_size is deliberately left at
 * zero (see init_main_thread in thread-wasm.c). */
uintptr_t *stackbegin;
uintptr_t *stackend;

void system_init(void)
{
    stackbegin = (uintptr_t *)emscripten_stack_get_base();
    stackend   = (uintptr_t *)emscripten_stack_get_end();
}

void system_reboot(void)
{
    /* Reloading is the closest thing a page has to a reboot. */
    EM_ASM({ location.reload(); });

    while (1)
        ;
}

void system_exception_wait(void)
{
    /* Reached after panicf(). There is nothing to wait for -- park forever,
     * yielding so the browser stays responsive and the panic text stays
     * readable on screen. */
    while (1)
        emscripten_sleep(100);
}

void power_off(void)
{
    /* A page cannot close itself reliably (window.close() only works for
     * script-opened windows), so behave like a device that hangs on shutdown
     * rather than pretending to power down. */
    EM_ASM({
        if (typeof document !== 'undefined' && document.body)
            document.body.style.filter = 'brightness(0.2)';
    });

    system_exception_wait();
}

/* STORAGE_HOSTFS: files come from libc, i.e. emscripten's MEMFS/IDBFS. There
 * is no block device to bring up. */
int hostfs_init(void)
{
    return 0;
}

int hostfs_flush(void)
{
    /* IDBFS needs an explicit syncfs() to persist; that is wired up when
     * persistence is added. MEMFS has nothing to flush. */
    return 0;
}
