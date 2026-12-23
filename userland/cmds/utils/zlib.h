// OS32 write returns 0 when a FAT volume or a pipe is full. gzwrite.c retries
// until all bytes are written, so report the full target as an error.
#include <errno.h>
#include <unistd.h>

static inline int write_or_full(int fd, const void *data, unsigned size)
{
    int written = write(fd, data, size);
    if (written == 0 && size != 0) {
        errno = ENOSPC;
        return -1;
    }
    return written;
}
#define write write_or_full
