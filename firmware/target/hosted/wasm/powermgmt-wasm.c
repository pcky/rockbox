/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Power management for the WebAssembly target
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

/* There is no battery behind a browser tab. The Battery Status API is
 * deprecated and unavailable in most browsers, so rather than report something
 * misleading this always shows a full, non-charging battery. */

#include <stdbool.h>

#include "config.h"
#include "kernel.h"
#include "powermgmt.h"
#include "power.h"

unsigned short battery_level_disksafe = 0;
unsigned short battery_level_shutoff = 0;

/* Unused under PERCENTAGE_MEASURE, but the core still references them. */
unsigned short percent_to_volt_discharge[11] = { 0 };
unsigned short percent_to_volt_charge[11] = { 0 };

int _battery_level(void)
{
    return 100;
}

#if CONFIG_CHARGING
/* Not reached: CONFIG_CHARGING is deliberately unset for this target. Kept so
 * that enabling it later is a compile error about intent, not a link failure. */
unsigned int power_input_status(void)
{
    return POWER_INPUT_NONE;
}

bool charging_state(void)
{
    return false;
}
#endif
