#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

void system_init(void)
{
}

void system_reboot(void)
{
    exit(1);
}

void system_exception_wait(void)
{
}

void panicf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "panicf: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    abort();
}

void **find_array_ptr(void **arr, void *ptr)
{
    while (*arr)
    {
        if (*arr == ptr)
            return arr;
        arr++;
    }
    return arr;
}

int remove_array_ptr(void **arr, void *ptr)
{
    void **p = find_array_ptr(arr, ptr);
    if (*p != ptr)
        return 0;

    do
    {
        p[0] = p[1];
        p++;
    } while (*p);

    return 1;
}
