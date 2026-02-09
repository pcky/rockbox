/***************************************************************************
 * Headless hosted LCD backend: no display output.
 ****************************************************************************/

#include "lcd.h"

void lcd_init_device(void)
{
}

void lcd_update(void)
{
}

void lcd_update_rect(int x, int y, int width, int height)
{
    (void)x;
    (void)y;
    (void)width;
    (void)height;
}
