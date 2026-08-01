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
#include "kernel.h"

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
 * is no block device to bring up -- what hostfs_init/flush actually do here
 * is mount BOOTDIR onto IndexedDB so config.cfg, the tagcache database,
 * playlists and resume state survive a reload, the same way usermedia-wasm.c
 * already does for /music.
 *
 * BOOTDIR is not empty when this runs: --preload-file bakes the .rockbox
 * tree (codecs, fonts, themes, lang) into the module, and that extraction
 * happens as part of emscripten's own startup, before hostfs_init() -- or
 * anything else in main() -- ever gets to run. Mounting IDBFS there directly
 * would shadow that preloaded content behind whatever IndexedDB happens to
 * hold (nothing, on a first visit), so the flow is: snapshot what preload
 * put there, mount, pull in anything already persisted, and if that turned
 * out to be empty (first visit), seed IndexedDB from the snapshot so codecs
 * and fonts are not missing on the very first boot. */
EM_ASYNC_JS(void, js_hostfs_persist_load, (const char *dir), {
    if (typeof FS === 'undefined') return;
    var root = UTF8ToString(dir);

    var snapshot = function(d) {
        var out = [];
        var entries;
        try { entries = FS.readdir(d); } catch (e) { return out; }
        for (var i = 0; i < entries.length; i++) {
            var name = entries[i];
            if (name === '.' || name === '..') continue;
            var full = d + '/' + name;
            var st;
            try { st = FS.stat(full); } catch (e) { continue; }
            if (FS.isDir(st.mode))
                out = out.concat(snapshot(full));
            else
                out.push({ path: full, data: FS.readFile(full) });
        }
        return out;
    };
    var baseline = snapshot(root);

    try {
        FS.mount(IDBFS, {}, root);
    } catch (e) {
        console.log('persistent .rockbox storage unavailable: ' + e);
        return;
    }

    await new Promise(function(resolve) {
        FS.syncfs(true, function(err) {
            if (err) console.log('loading persisted .rockbox failed: ' + err);
            resolve();
        });
    });

    var seeded = false;
    try { FS.stat(root + '/codecs'); seeded = true; } catch (e) { /* empty */ }

    if (!seeded) {
        var mkdirp = function(path) {
            var parts = path.split('/').filter(function(p) { return p.length; });
            var cur = '';
            for (var i = 0; i < parts.length; i++) {
                cur += '/' + parts[i];
                try { FS.mkdir(cur); } catch (e) { /* already exists */ }
            }
        };
        for (var i = 0; i < baseline.length; i++) {
            var f = baseline[i];
            mkdirp(f.path.substring(0, f.path.lastIndexOf('/')));
            FS.writeFile(f.path, f.data);
        }
        await new Promise(function(resolve) {
            FS.syncfs(false, function(err) {
                if (err) console.log('seeding persisted .rockbox failed: ' + err);
                resolve();
            });
        });
    }

    Module.__rockboxPersistRoot = root;
});

/* Fire-and-forget: used for the periodic background sync, where blocking the
 * calling fiber for however long IndexedDB takes would be an audible pump
 * stall. hostfs_flush() below uses the blocking form instead, since that
 * only runs during an actual shutdown, where waiting is the point. */
EM_JS(void, js_hostfs_persist_flush, (), {
    if (typeof FS === 'undefined' || !Module.__rockboxPersistRoot) return;
    FS.syncfs(false, function(err) {
        if (err) console.log('saving .rockbox failed: ' + err);
    });
});

EM_ASYNC_JS(void, js_hostfs_persist_flush_blocking, (), {
    if (typeof FS === 'undefined' || !Module.__rockboxPersistRoot) return;
    await new Promise(function(resolve) {
        FS.syncfs(false, function(err) {
            if (err) console.log('saving .rockbox failed: ' + err);
            resolve();
        });
    });
});

/* Best-effort: catches the far more common case of the user just closing the
 * tab or navigating away, rather than using Rockbox's own power-off menu.
 * pagehide fires more reliably than beforeunload on mobile Safari, though
 * neither guarantees the async IndexedDB write actually finishes in time. */
EM_JS(void, js_hostfs_persist_flush_on_unload, (), {
    if (typeof window === 'undefined') return;
    window.addEventListener('pagehide', function() {
        if (typeof FS !== 'undefined' && Module.__rockboxPersistRoot)
            FS.syncfs(false, function() {});
    });
});

static void hostfs_persist_poll(void)
{
    static int countdown;
    if (--countdown > 0)
        return;
    countdown = HZ * 15;

    js_hostfs_persist_flush();
}

int hostfs_init(void)
{
    js_hostfs_persist_load(BOOTDIR);
    js_hostfs_persist_flush_on_unload();
    tick_add_task(hostfs_persist_poll);
    return 0;
}

int hostfs_flush(void)
{
    js_hostfs_persist_flush_blocking();
    return 0;
}
