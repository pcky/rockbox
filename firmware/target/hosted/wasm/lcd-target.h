/* The canvas framebuffer that drivers/lcd-memframe.c blits from. */
#ifndef _LCD_TARGET_H_
#define _LCD_TARGET_H_

#include "lcd.h"

extern fb_data *wasm_framebuffer;

#define LCD_FRAMEBUF_ADDR(col, row) (wasm_framebuffer + (row) * LCD_WIDTH + (col))

#endif /* _LCD_TARGET_H_ */
