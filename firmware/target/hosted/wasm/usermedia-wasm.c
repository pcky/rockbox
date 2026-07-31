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
 * explicitly. Files dropped on the page (or chosen with the picker) are written
 * into MEMFS under /music, where Rockbox's file browser already looks.
 *
 * MEMFS is RAM, so an imported library costs real memory and does not survive a
 * reload. That is the tradeoff for needing no permissions and no persistence
 * prompt; IDBFS-backed persistence is a separate concern from getting the bytes
 * in at all.
 *
 * Deliberately no File System Access API: it would give persistent directory
 * handles, but it is Chromium-only and requires a user gesture per session.
 * Drag-and-drop plus <input type=file> works everywhere, including mobile.
 */

#include <emscripten/emscripten.h>

#include "config.h"
#include "system.h"

#define USER_MEDIA_DIR "/music"

EM_JS(void, js_usermedia_init, (const char *dir), {
    if (typeof document === 'undefined') return;

    var root = UTF8ToString(dir);

    /* mkdir -p, since the preloaded bundle may not contain it */
    var mkdirp = function(path) {
        var parts = path.split('/').filter(function(p) { return p.length; });
        var cur = '';
        for (var i = 0; i < parts.length; i++) {
            cur += '/' + parts[i];
            try { FS.mkdir(cur); } catch (e) { /* already exists */ }
        }
    };
    mkdirp(root);

    var status = function(msg) {
        var el = document.getElementById('rb_media_status');
        if (el) el.textContent = msg;
    };

    var writeFile = function(relpath, buf) {
        /* Keep any directory structure the user dragged in, so albums stay
         * albums rather than collapsing into one flat folder.
         *
         * Done with string ops rather than regex literals on purpose: an
         * EM_JS body passes through the C preprocessor, which mangles the
         * escaped slashes in something like /^\/+/ and leaves a broken
         * expression behind. */
        var clean = relpath;
        while (clean.charAt(0) === '/')
            clean = clean.substring(1);
        while (clean.indexOf('..') !== -1)
            clean = clean.split('..').join('');
        var full = root + '/' + clean;
        var dir = full.substring(0, full.lastIndexOf('/'));
        mkdirp(dir);
        FS.writeFile(full, new Uint8Array(buf));
        return full;
    };

    var importFiles = function(entries) {
        var total = entries.length, done = 0, bytes = 0;
        if (!total) return;
        status('importing 0/' + total + '...');

        var next = function(i) {
            if (i >= total) {
                status('imported ' + done + ' file(s), ' +
                       (bytes / 1048576).toFixed(1) + ' MB into ' + root +
                       ' - browse there in Rockbox');
                return;
            }
            var ent = entries[i];
            var reader = new FileReader();
            reader.onload = function() {
                try {
                    writeFile(ent.path, reader.result);
                    done++;
                    bytes += reader.result.byteLength;
                } catch (e) {
                    console.log('import failed for ' + ent.path + ': ' + e);
                }
                if ((i % 5) === 0 || i === total - 1)
                    status('importing ' + (i + 1) + '/' + total + '...');
                next(i + 1);
            };
            reader.onerror = function() {
                console.log('read failed for ' + ent.path);
                next(i + 1);
            };
            reader.readAsArrayBuffer(ent.file);
        };
        next(0);
    };

    /* --- drag and drop, including whole folders --- */
    var walkEntry = function(entry, prefix, out, done) {
        if (entry.isFile) {
            entry.file(function(f) {
                out.push({ file: f, path: prefix + f.name });
                done();
            }, done);
        } else if (entry.isDirectory) {
            var reader = entry.createReader();
            var readBatch = function() {
                reader.readEntries(function(ents) {
                    if (!ents.length) { done(); return; }
                    var pending = ents.length;
                    ents.forEach(function(e) {
                        walkEntry(e, prefix + entry.name + '/', out, function() {
                            if (--pending === 0) readBatch();
                        });
                    });
                }, done);
            };
            readBatch();
        } else {
            done();
        }
    };

    document.addEventListener('dragover', function(e) {
        e.preventDefault();
        status('drop to import');
    });

    document.addEventListener('drop', function(e) {
        e.preventDefault();
        var items = e.dataTransfer.items;
        var out = [];

        if (items && items.length && items[0].webkitGetAsEntry) {
            var pending = items.length;
            for (var i = 0; i < items.length; i++) {
                var entry = items[i].webkitGetAsEntry();
                if (!entry) { if (--pending === 0) importFiles(out); continue; }
                walkEntry(entry, '', out, function() {
                    if (--pending === 0) importFiles(out);
                });
            }
        } else {
            var fl = e.dataTransfer.files;
            for (var j = 0; j < fl.length; j++)
                out.push({ file: fl[j], path: fl[j].name });
            importFiles(out);
        }
    });

    /* --- picker, for browsers/devices where dropping is awkward --- */
    var bar = document.createElement('div');
    bar.style.font = '13px sans-serif';
    bar.style.margin = '8px 0';

    var mk = function(label, dirmode) {
        var input = document.createElement('input');
        input.type = 'file';
        input.multiple = true;
        if (dirmode) { input.webkitdirectory = true; input.directory = true; }
        input.style.display = 'none';
        input.addEventListener('change', function() {
            var out = [];
            for (var i = 0; i < input.files.length; i++) {
                var f = input.files[i];
                out.push({ file: f, path: f.webkitRelativePath || f.name });
            }
            importFiles(out);
            input.value = '';
        });
        var btn = document.createElement('button');
        btn.textContent = label;
        btn.style.marginRight = '8px';
        btn.addEventListener('click', function() { input.click(); });
        bar.appendChild(btn);
        bar.appendChild(input);
    };

    mk('Add files', false);
    mk('Add folder', true);

    var st = document.createElement('span');
    st.id = 'rb_media_status';
    st.textContent = 'or drag music onto this page (imported to ' + root + ')';
    bar.appendChild(st);

    var canvas = document.getElementById('canvas');
    if (canvas && canvas.parentNode)
        canvas.parentNode.insertBefore(bar, canvas.nextSibling);
    else
        document.body.appendChild(bar);
});

void usermedia_init(void)
{
    js_usermedia_init(USER_MEDIA_DIR);
}
