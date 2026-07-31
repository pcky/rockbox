/* The browser has no backlight; these keep the shared backlight thread happy. */
#ifndef _BACKLIGHT_TARGET_H_
#define _BACKLIGHT_TARGET_H_

#include <stdbool.h>

bool backlight_hw_init(void);
void backlight_hw_on(void);
void backlight_hw_off(void);

#endif /* _BACKLIGHT_TARGET_H_ */
