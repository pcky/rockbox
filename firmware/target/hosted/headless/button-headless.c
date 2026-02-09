/***************************************************************************
 * Headless hosted button backend: no input device.
 ****************************************************************************/

#include "button.h"

void button_init_device(void)
{
}

#ifdef HAVE_BUTTON_DATA
int button_read_device(int *data)
{
    if (data)
        *data = 0;
    return BUTTON_NONE;
}
#else
int button_read_device(void)
{
    return BUTTON_NONE;
}
#endif

#ifdef HAS_BUTTON_HOLD
bool button_hold(void)
{
    return false;
}
#endif
