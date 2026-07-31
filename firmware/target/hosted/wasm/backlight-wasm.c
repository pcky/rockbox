/* No backlight in a browser tab. The shared backlight thread still runs so
 * that timeouts and the "backlight on" notifications behave normally. */
#include "config.h"
#include "backlight-target.h"

bool backlight_hw_init(void)
{
    return true;
}

void backlight_hw_on(void)
{
}

void backlight_hw_off(void)
{
}
