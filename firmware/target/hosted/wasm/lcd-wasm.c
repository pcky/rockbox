/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * LCD driver for the WebAssembly target: Rockbox framebuffer -> <canvas>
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

#include <string.h>
#include <emscripten/emscripten.h>

#include "config.h"
#include "lcd.h"
#include "system.h"

/* Rockbox's framebuffer at LCD_DEPTH 24 is packed BGR, three bytes per pixel
 * (see struct _fb_pixel in lcd.h). ImageData wants RGBA, so a conversion is
 * unavoidable; do it into a scratch buffer and hand JS a plain byte range.
 * Only the dirty rect is converted and uploaded. */
static uint8_t rgba_buf[LCD_WIDTH * LCD_HEIGHT * 4];

EM_JS(void, js_lcd_init, (int w, int h), {
    /* Headless (node) smoke tests have no DOM; run without a display rather
     * than aborting, so the kernel and scheduler can be exercised there. */
    if (typeof document === 'undefined') return;

    /* The page (wasm-spike/webapp/, a Svelte app) owns the whole DOM/layout
     * now: it renders #canvas itself and puts it on Module.canvas before
     * rockbox.js loads, same as the stock emcc shell's inline script used to.
     * This driver only owns the pixel contract -- backing-store size and the
     * 2D context -- never CSS display size; Screen.svelte's ResizeObserver
     * does the crisp-integer-zoom sizing that used to live here. */
    var c = document.getElementById('canvas');
    if (!c) {
        c = document.createElement('canvas');
        c.id = 'canvas';
        document.body.appendChild(c);
    }

    c.width = w;
    c.height = h;
    Module.__lcdCtx = c.getContext('2d', { alpha: false });
    Module.__lcdCtx.imageSmoothingEnabled = false;
});

EM_JS(void, js_lcd_blit, (const uint8_t *buf, int x, int y, int w, int h), {
    var ctx = Module.__lcdCtx;
    if (typeof document === 'undefined') return;
    if (!ctx) return;
    var img = ctx.createImageData(w, h);
    img.data.set(HEAPU8.subarray(buf, buf + w * h * 4));
    ctx.putImageData(img, x, y);
});

void lcd_init_device(void)
{
    extern void usermedia_init(void);

    js_lcd_init(LCD_WIDTH, LCD_HEIGHT);

    /* After the canvas exists, so the import controls can sit beside it. */
    usermedia_init();
}

void lcd_update_rect(int x, int y, int width, int height)
{
    if (x + width > LCD_WIDTH)
        width = LCD_WIDTH - x;      /* clip right */
    if (x < 0)
        width += x, x = 0;          /* clip left */
    if (width <= 0)
        return;

    if (y + height > LCD_HEIGHT)
        height = LCD_HEIGHT - y;    /* clip bottom */
    if (y < 0)
        height += y, y = 0;         /* clip top */
    if (height <= 0)
        return;

    uint8_t *dst = rgba_buf;

    for (int row = 0; row < height; row++)
    {
        const fb_data *src = FBADDR(x, y + row);

        for (int col = 0; col < width; col++)
        {
            *dst++ = src->r;
            *dst++ = src->g;
            *dst++ = src->b;
            *dst++ = 0xff;
            src++;
        }
    }

    js_lcd_blit(rgba_buf, x, y, width, height);
}

void lcd_update(void)
{
    lcd_update_rect(0, 0, LCD_WIDTH, LCD_HEIGHT);
}

int lcd_get_dpi(void)
{
    /* Nothing meaningful to report: CSS pixels are not physical ones, and the
     * canvas may be scaled arbitrarily. Matches what other hosted app targets
     * assume. */
    return 160;
}
