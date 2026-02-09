/***************************************************************************
 * Headless hosted button backend: keyboard input from terminal (stdin).
 ****************************************************************************/

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <termios.h>
#include <unistd.h>

#include "button.h"

static int tty_fd = -1;
static bool tty_ready = false;
static bool tty_saved = false;
static bool tty_opened = false;
static struct termios tty_orig;
static bool key_debug = false;
static int latched_button = BUTTON_NONE;
static int latched_repeats = 0;

static void restore_terminal(void)
{
    if (tty_ready && tty_saved)
        tcsetattr(tty_fd, TCSANOW, &tty_orig);
    if (tty_opened && tty_fd >= 0)
        close(tty_fd);
}

static int map_input_byte(unsigned char ch)
{
    static int esc_state = 0;

    /* Parse ANSI escape arrows: ESC [ A/B/C/D */
    if (esc_state == 1)
    {
        if (ch == '[')
            esc_state = 2;
        else
            esc_state = 0;
        return BUTTON_NONE;
    }
    if (esc_state == 2)
    {
        esc_state = 0;
        switch (ch)
        {
            case 'A': return BUTTON_UP;
            case 'B': return BUTTON_DOWN;
            case 'C': return BUTTON_RIGHT;
            case 'D': return BUTTON_LEFT;
            default: return BUTTON_NONE;
        }
    }

    if (ch == 0x1b)
    {
        esc_state = 1;
        return BUTTON_NONE;
    }

    switch (ch)
    {
        case 'k':
        case 'w': return BUTTON_UP;
        case 'j':
        case 's': return BUTTON_DOWN;
        case 'h':
        case 'a': return BUTTON_LEFT;
        case 'l':
        case 'd': return BUTTON_RIGHT;
        case '\r':
        case '\n':
        case ' ': return BUTTON_CENTER;
        case 'm': return BUTTON_MENU;
        case 'n': return BUTTON_SCROLL_FWD;
        case 'p': return BUTTON_SCROLL_BACK;
        case 'q':
        case 0x7f:
        case '\b': return BUTTON_BACK;
        case 'x': return BUTTON_POWER;
        default: return BUTTON_NONE;
    }
}

void button_init_device(void)
{
    struct termios t;
    int flags;
    const char *dbg_env = getenv("ROCKBOX_HEADLESS_KEY_DEBUG");

    tty_fd = STDIN_FILENO;
    tty_opened = false;
    if (!isatty(tty_fd))
    {
        tty_fd = open("/dev/tty", O_RDONLY | O_NONBLOCK);
        if (tty_fd < 0)
            return;
        tty_opened = true;
    }

    if (tcgetattr(tty_fd, &tty_orig) != 0)
        return;

    tty_saved = true;
    t = tty_orig;
    t.c_iflag &= (tcflag_t)~(ICRNL | IXON);
    t.c_lflag &= (tcflag_t)~(ICANON | ECHO);
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = 0;
    if (tcsetattr(tty_fd, TCSANOW, &t) != 0)
        return;

    flags = fcntl(tty_fd, F_GETFL);
    if (flags >= 0)
        fcntl(tty_fd, F_SETFL, flags | O_NONBLOCK);

    key_debug = (dbg_env && *dbg_env && strcmp(dbg_env, "0") != 0);
    tty_ready = true;
    atexit(restore_terminal);
}

static int read_button_event(void)
{
    if (latched_repeats > 0)
    {
        latched_repeats--;
        return latched_button;
    }

    if (latched_button != BUTTON_NONE)
    {
        latched_button = BUTTON_NONE;
        return BUTTON_NONE;
    }

    if (!tty_ready)
        return BUTTON_NONE;

    while (1)
    {
        unsigned char ch;
        int b;
        ssize_t n = read(tty_fd, &ch, 1);
        if (n == 0)
            return BUTTON_NONE;
        if (n < 0)
        {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                return BUTTON_NONE;
            return BUTTON_NONE;
        }

        b = map_input_byte(ch);
        if (b == BUTTON_NONE)
            continue;

        if (key_debug)
            fprintf(stderr, "headlessapp: key ch=0x%02x -> button=0x%x\n", ch, b);

        /* Return key for two polls so Rockbox debounce accepts it. */
        latched_button = b;
        latched_repeats = 1;
        return b;
    }
}

#ifdef HAVE_BUTTON_DATA
int button_read_device(int *data)
{
    if (data)
        *data = 0;
    return read_button_event();
}
#else
int button_read_device(void)
{
    return read_button_event();
}
#endif

#ifdef HAS_BUTTON_HOLD
bool button_hold(void)
{
    return false;
}
#endif
