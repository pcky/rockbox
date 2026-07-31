/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Runtime code loading for the WebAssembly target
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

/* Same shape as lc-unix.c, but this target's dlopen has properties worth
 * keeping visible: it is an Asyncify operation, so loading a codec suspends
 * the calling fiber and resumes it once the module has been instantiated.
 * That is why codec loading works at all from Rockbox's codec thread -- see
 * wasm-spike/README.md, spike C.
 */

#include <stdio.h>
#include <stdlib.h>
#include <dlfcn.h>

#include "config.h"
#include "file.h"          /* MAX_PATH */
#include "load_code.h"
#include "filesystem-app.h"
#include "debug.h"

/* Set to 1 to trace the load/unload cycle on the console. */
#define LC_WASM_TRACE 1

void *lc_open(const char *filename, unsigned char *buf, size_t buf_size)
{
    (void)buf;
    (void)buf_size;
    char path[MAX_PATH];

    const char *fpath = handle_special_dirs(filename, 0, path, sizeof(path));

    void *handle = dlopen(fpath, RTLD_NOW);

#if LC_WASM_TRACE
    printf("[lc] open %s -> %p%s%s\n", fpath, handle,
           handle ? "" : " ERROR: ", handle ? "" : dlerror());
#endif

    if (handle == NULL)
    {
        DEBUGF("failed to load %s\n", filename);
        DEBUGF("lc_open(%s): %s\n", filename, dlerror());
    }

    return handle;
}

void *lc_get_header(void *handle)
{
    char *ret = dlsym(handle, "__header");
    if (ret == NULL)
        ret = dlsym(handle, "___header");

#if LC_WASM_TRACE
    if (ret)
    {
        /* codecs.c rejects on magic / target_id / api_version, and the reject
         * path looks identical to a successful load from out here (open,
         * header, close). Print what it will be checking. */
        const struct lc_header *h = (const struct lc_header *)ret;
        printf("[lc] header %p -> %p  magic=0x%08lx target=%u api=%u"
               " (want target=%u)\n",
               handle, ret, (unsigned long)h->magic,
               (unsigned)h->target_id, (unsigned)h->api_version,
               (unsigned)TARGET_ID);
    }
    else
    {
        printf("[lc] header %p -> NULL (no __header symbol)\n", handle);
    }
#endif

    return ret;
}

void lc_close(void *handle)
{
#if LC_WASM_TRACE
    printf("[lc] close %p\n", handle);
#endif

    dlclose(handle);
}
