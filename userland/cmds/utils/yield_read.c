#include "os32api.h"

int __real__read(int fd, char *ptr, int len);

int __wrap__read(int fd, char *ptr, int len)
{
    os32_yield_tick();
    return __real__read(fd, ptr, len);
}

int __wrap_read(int fd, char *ptr, int len)
{
    return __wrap__read(fd, ptr, len);
}
