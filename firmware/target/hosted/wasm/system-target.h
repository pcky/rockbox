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

#ifndef __SYSTEM_TARGET_H__
#define __SYSTEM_TARGET_H__

#include <stddef.h>

/* NOT kernel-unix.h: its IRQ macros are no-ops, which is wrong here because
 * tick tasks really do run at a point Rockbox expects to be maskable. See the
 * comment in system-wasm.h. */
#include "system-wasm.h"
#include "system-hosted.h"

#define NEED_GENERIC_BYTESWAPS

/* Reported in the debug menu next to C-stack usage. Sizing the asyncify stack
 * wrong otherwise shows up as an unexplained trap rather than a number. */
size_t wasm_asyncify_usage(const void *ctx_fiber, const void *asyncify_stack);

#endif /* __SYSTEM_TARGET_H__ */
