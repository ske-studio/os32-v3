#include <stdint.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "../utils/runtime.c"

void fsck_printf(const char *, ...);
static int fail_cache, fail_trial, mandatory, calls;
void *__real_malloc(size_t);
void *__real_fsck_must_malloc(size_t);

void *__wrap_malloc(size_t bytes)
{
    if ((fail_trial && bytes >= 308 * 1024) || (mandatory && fail_cache && calls == 2))
        return NULL;
    return __real_malloc(bytes);
}

void *__wrap_fsck_must_malloc(size_t bytes)
{
    calls++;
    mandatory = 1;
    void *p = __real_fsck_must_malloc(bytes);
    mandatory = 0;
    return p;
}

int os32_dev_open(const char *path, int flags)
{
    fail_cache = !strcmp(path, "cache");
    fail_trial = !strcmp(path, "trial");
    // Linux O_LARGEFILE for the guest ABI.
#ifdef __PPC__
    int large = 0200000;
#else
    int large = 0100000;
#endif
    return call(5, (int)path, (flags & 3) | large, 0);
}

int os32_dev_close(int fd) { return close(fd); }
int os32_dev_read(int fd, void *p, size_t n) { return read(fd, p, n); }
int os32_dev_write(int fd, const void *p, size_t n) { return write(fd, (void *)p, n); }

// QEMU user ABI, _llseek(fd, high, low, result, whence).
int64_t os32_dev_seek(int fd, int64_t pos, int whence)
{
    int64_t result;
    unsigned high = (uint64_t)pos >> 32;
#ifdef __PPC__
    register int nr asm("r0") = 140;
    register int rc asm("r3") = fd;
    register unsigned hi asm("r4") = high;
    register unsigned lo asm("r5") = pos;
    register int64_t *out asm("r6") = &result;
    register int base asm("r7") = whence;
    asm volatile("sc" : "+r"(rc) : "r"(nr), "r"(hi), "r"(lo), "r"(out), "r"(base)
                 : "memory", "cc");
#else
    int rc;
    asm volatile("int $0x80" : "=a"(rc) : "a"(140), "b"(fd), "c"(high),
                 "d"((unsigned)pos), "S"(&result), "D"(whence) : "memory");
#endif
    if (!rc && result > UINT32_MAX)
        fsck_printf("seek %lld sector %llu\n", (long long)result, (unsigned long long)result / 512);
    return rc ? -1 : result;
}

int gettimeofday(struct timeval *tv, void *tz)
{
    *tv = (struct timeval){ .tv_sec = 1700000000 };
    return 0;
}
