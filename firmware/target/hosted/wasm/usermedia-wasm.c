/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * User media import for the WebAssembly target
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

/* A browser tab cannot see the user's disk, so music has to be handed to it
 * explicitly. Files dropped on the page (or chosen with a picker) are
 * written under /music, which is IDBFS-backed: mounting it and syncing from
 * IndexedDB at boot (js_music_mount_and_load, below) is what lets a picked
 * library survive a reload, and every import batch syncs back out afterward.
 *
 * The drag-and-drop/file-picker/sample-loader UI itself lives in the Svelte
 * PWA now (wasm-spike/webapp/src/lib/media.ts) -- it writes into this same
 * /music (and a plain, never-synced /sample-tracks for the dev sample set)
 * directly via FS once Module's runtime is ready. This file keeps only the
 * boot-time mount, which has to run as part of Rockbox's own boot sequence
 * so the core sees previously-imported files immediately rather than racing
 * an async load. */

#include <emscripten/emscripten.h>

#include "config.h"
#include "system.h"

#define USER_MEDIA_DIR "/music"

/* Mount /music on IDBFS and block (via Asyncify) until the persisted tree has
 * been pulled in, so Rockbox's own boot -- which continues right after this
 * call returns -- sees previously-imported files immediately instead of
 * racing an async load. Falls back to a plain (non-persistent) directory if
 * IndexedDB is unavailable, e.g. Safari private browsing. */
EM_ASYNC_JS(void, js_music_mount_and_load, (const char *dir), {
    if (typeof FS === 'undefined') return;
    var root = UTF8ToString(dir);

    try { FS.mkdir(root); } catch (e) { /* already exists */ }

    try {
        FS.mount(IDBFS, {}, root);
    } catch (e) {
        console.log('persistent music storage unavailable: ' + e);
        return;
    }

    await new Promise(function(resolve) {
        FS.syncfs(true, function(err) {
            if (err) console.log('loading persisted music failed: ' + err);
            Module.__musicPersistRoot = root;
            resolve();
        });
    });
});

void usermedia_init(void)
{
    js_music_mount_and_load(USER_MEDIA_DIR);
}
