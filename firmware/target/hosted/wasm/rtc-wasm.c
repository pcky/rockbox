/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * RTC for the WebAssembly target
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

/* target/hosted/rtc.c drives /dev/rtc, which does not exist here. Emscripten
 * maps time() and localtime() onto the host clock, so the whole RTC reduces to
 * libc. The clock is inherently read-only: a page cannot set the user's system
 * time, so rtc_write_datetime() reports failure rather than pretending. */

#include <time.h>
#include "config.h"
#include "rtc.h"

void rtc_init(void)
{
}

int rtc_read_datetime(struct tm *tm)
{
    time_t now = time(NULL);
    struct tm *host = localtime(&now);

    if (!host)
        return 0;

    *tm = *host;
    return 1;
}

int rtc_write_datetime(const struct tm *tm)
{
    (void)tm;
    /* Not settable from inside a browser tab. */
    return 0;
}
