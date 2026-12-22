#include <fcntl.h>
#include <stdarg.h>
#include <string.h>

/* Redirect only the guest distribution path into the host fixture directory. */
int __real_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...)
{
    if (!strcmp(path, "/sys/share/mucom88/mucompcm.bin"))
        path = "distributed-mucompcm.bin";
    if (flags & O_CREAT) {
        va_list args;
        va_start(args, flags);
        int mode = va_arg(args, int);
        va_end(args);
        return __real_open(path, flags, mode);
    }
    return __real_open(path, flags);
}
