/*
 * This config file is for the WebAssembly (Emscripten) application
 *
 * Hosted, but deliberately NOT PLATFORM_SDL: the browser is driven through
 * thin target drivers (framebuffer blit, PCM ring, latched key bitmask) in the
 * shape of a real embedded target like samsungypr0, rather than through the
 * SDL simulator layer. Staying hosted is what gives us libc, MEMFS/IDBFS via
 * filesystem-unix.c, and dlopen-based codec loading -- none of which a native
 * target could provide under wasm.
 */

/* We don't run on hardware directly */
#define CONFIG_PLATFORM (PLATFORM_HOSTED|PLATFORM_WASM)
#define HAVE_FPU

/* For Rolo and boot loader */
#define MODEL_NUMBER 101

#define MODEL_NAME   "Rockbox WebAssembly"

#define USB_NONE

/* define this if you have a colour LCD */
#define HAVE_LCD_COLOR

/* define this if you want album art for this target */
#define HAVE_ALBUMART

/* define this to enable bitmap scaling */
#define HAVE_BMP_SCALING

/* define this to enable JPEG decoding */
#define HAVE_JPEG

/* define this if you have access to the quickscreen */
#define HAVE_QUICKSCREEN

/* define this if you would like tagcache to build on this target */
#define HAVE_TAGCACHE

/* LCD dimensions
 *
 * overriden by configure for application builds */
#ifndef LCD_WIDTH
#define LCD_WIDTH  320
#endif

#ifndef LCD_HEIGHT
#define LCD_HEIGHT 240
#endif

/* RGB888 matches what a canvas ImageData wants, so lcd_update() is a straight
 * copy with an alpha fixup rather than a per-pixel conversion. */
#define LCD_DEPTH  24
#define LCD_PIXELFORMAT RGB888

/* define this if you have a real-time clock */
#define CONFIG_RTC RTC_HOSTED

/* Virtual timer base. There is no hardware counter; kernel-wasm.c converts
 * requested cycles into whole Rockbox ticks, so this only sets the unit
 * callers compute in. */
#define TIMER_FREQ 1000000

/* The number of bytes reserved for loadable codecs */
#define CODEC_SIZE 0x100000

/* The number of bytes reserved for loadable plugins */
#define PLUGIN_BUFFER_SIZE 0x80000

#define AB_REPEAT_ENABLE

/* define this to indicate your device's keypad */
#define CONFIG_KEYPAD WASM_PAD

/* Define this if a programmable hotkey is mapped */
#define HAVE_HOTKEY

#define BOOTDIR "/.rockbox"

/* No battery to measure: report a percentage directly rather than pretending
 * to read a voltage curve. */
#define CONFIG_BATTERY_MEASURE PERCENTAGE_MEASURE
#define HAVE_SW_POWEROFF

/* No special storage: files come from libc, i.e. MEMFS/IDBFS */
#define CONFIG_STORAGE STORAGE_HOSTFS
#define HAVE_STORAGE_FLUSH

/* Software volume: there is no hardware mixer behind Web Audio */
#define HAVE_SW_VOLUME_CONTROL
#define HAVE_SW_TONE_CONTROLS
