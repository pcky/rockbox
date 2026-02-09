/*
 * This config file is for a hosted headless application target.
 */

#define CONFIG_PLATFORM (PLATFORM_HOSTED)
#define HAVE_FPU

/* For Rolo and boot loader */
#define MODEL_NUMBER 125
#define MODEL_NAME   "Headless Hosted"

#define USB_NONE
#define CONFIG_STORAGE STORAGE_HOSTFS
#define HAVE_STORAGE_FLUSH

#define CONFIG_RTC RTC_HOSTED

/* Keep hosted UI requirements minimal. */
#ifndef LCD_WIDTH
#define LCD_WIDTH 320
#endif
#ifndef LCD_HEIGHT
#define LCD_HEIGHT 240
#endif
#define LCD_DEPTH 24
#define LCD_PIXELFORMAT RGB888
#define LCD_DPI 160
#define HAVE_LCD_COLOR
#define CONFIG_LCD LCD_COWOND2

/* Reuse a known keypad map but provide a no-input driver. */
#define CONFIG_KEYPAD SDL_PAD

/* Playback pipeline settings */
#define CODEC_SIZE 0x100000
#define PLUGIN_BUFFER_SIZE 0x80000
#define HAVE_SW_TONE_CONTROLS
#define HAVE_SW_VOLUME_CONTROL
#define HAVE_DUMMY_CODEC

#define BOOTDIR "/.rockbox"
#define CPU_FREQ 1000000000
