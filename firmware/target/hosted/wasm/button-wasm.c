/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Button driver for the WebAssembly target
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

/* DOM key events are latched into a bitmask in JS; button.c polls us from the
 * tick and does all the repeat/long-press work itself. That makes this driver
 * considerably simpler than button-sdl.c, which has to pump an event queue. */

#include <emscripten/emscripten.h>

#include "config.h"
#include "button.h"

EM_JS(void, js_button_init, (), {
    Module.__btn = 0;
    if (typeof window === 'undefined') return;

    /* Keep the mapping here rather than in C so the key names stay readable.
     * Values must match BUTTON_* in button-target.h. */
    var map = {
        'ArrowUp':    0x01,
        'ArrowDown':  0x02,
        'ArrowLeft':  0x04,
        'ArrowRight': 0x08,
        'Enter':      0x10,   /* SELECT */
        'm':          0x20,   /* MENU */
        'Backspace':  0x40,   /* BACK */
        'Escape':     0x40,
        ' ':          0x80,   /* USER / play */
        'p':          0x100   /* POWER */
    };

    window.addEventListener('keydown', function(e) {
        var b = map[e.key];
        if (b !== undefined) { Module.__btn |= b; e.preventDefault(); }
    });
    window.addEventListener('keyup', function(e) {
        var b = map[e.key];
        if (b !== undefined) { Module.__btn &= ~b; e.preventDefault(); }
    });
    /* A tab that loses focus would otherwise keep keys stuck down. */
    window.addEventListener('blur', function() { Module.__btn = 0; });

    /* The on-screen D-pad is now a Svelte component (wasm-spike/webapp/,
     * Controls.svelte) that writes the same bits into Module.__btn on
     * pointer events -- see src/lib/buttonBits.ts for the mirrored values.
     * This driver owns only the bitmask and the keyboard listeners above. */
});

EM_JS(int, js_button_read, (), { return Module.__btn | 0; });

void button_init_device(void)
{
    js_button_init();
}

int button_read_device(void)
{
    return js_button_read();
}
