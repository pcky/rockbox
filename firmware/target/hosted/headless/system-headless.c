/***************************************************************************
 * Headless hosted system glue.
 ****************************************************************************/

#include <stdlib.h>
#include <unistd.h>

#include "system.h"
#include "mv.h"
#include "filesystem-hosted.h"

uintptr_t *stackbegin;
uintptr_t *stackend;

long cpu_frequency = CPU_FREQ;

/* forward declaration */
bool os_file_exists(const char *ospath);

void power_off(void)
{
    exit(EXIT_SUCCESS);
}

void system_init(void)
{
    static int *s;
    stackbegin = stackend = (uintptr_t *)&s;
}

void system_reboot(void)
{
    exit(EXIT_SUCCESS);
}

void system_exception_wait(void)
{
    sleep(1);
}

bool hostfs_removable(IF_MD_NONVOID(int drive))
{
#ifdef HAVE_MULTIDRIVE
    if (drive > 0)
        return true;
    else
#endif
#ifdef HAVE_HOTSWAP_STORAGE_AS_MAIN
        return true;
#else
        return false;
#endif
}

bool hostfs_present(IF_MD_NONVOID(int drive))
{
#ifdef HAVE_MULTIDRIVE
    if (drive > 0)
#if defined(MULTIDRIVE_DEV)
        return os_file_exists(MULTIDRIVE_DEV);
#else
        return true;
#endif
    else
#endif
#ifdef HAVE_HOTSWAP_STORAGE_AS_MAIN
        return os_file_exists(ROOTDRIVE_DEV);
#else
        return true;
#endif
}

#ifdef HAVE_MULTIDRIVE
int volume_drive(int drive)
{
    return drive;
}
#endif

#ifdef CONFIG_STORAGE_MULTI
int hostfs_driver_type(int drive)
{
#if (CONFIG_STORAGE & STORAGE_USB)
    return drive > 0 ? STORAGE_USB_NUM : STORAGE_HOSTFS_NUM;
#else
    return drive > 0 ? STORAGE_SD_NUM : STORAGE_HOSTFS_NUM;
#endif
}
#endif

int hostfs_init(void)
{
    return 0;
}

int hostfs_flush(void)
{
    sync();
    return 0;
}

#ifdef HAVE_HOTSWAP
bool volume_removable(int volume)
{
    return hostfs_removable(volume);
}

bool volume_present(int volume)
{
    return hostfs_present(volume);
}
#endif

int volume_partition(int volume)
{
    (void)volume;
    return 0;
}
