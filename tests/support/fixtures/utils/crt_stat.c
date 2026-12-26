/* Exercise the newlib adapter with a kernel reply at the signed size limit. */
#include "sdk/crt/syscalls.c"
#include "tests/support/fixtures/fail.h"

static int error;
int *__errno(void) { return &error; }
static OS32_Stat64 answer;

static int by_fd(int fd, OS32_Stat64 *buf, u32 n)
{
    if (n != sizeof(answer)) return OS32_ERR_INVAL;
    *buf = answer;
    return 0;
}

static int by_name(const char *path, OS32_Stat64 *buf, u32 n)
{
    return by_fd(0, buf, n);
}

static KernelAPI api = {.sys_stat64 = by_name, .sys_fstat64 = by_fd};
KernelAPI *kapi = &api;

void _start(void)
{
    static const struct { u32 lo, hi, size; int expected; } cases[] = {
        {0x7fffffff, 0, sizeof(answer), 0},
        {0x80000000, 0, sizeof(answer), EOVERFLOW},
        {0, 1, sizeof(answer), EOVERFLOW},
        {0, 0, 4, EINVAL}
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        answer.size = cases[i].size;
        answer.st_size_lo = cases[i].lo;
        answer.st_size_hi = cases[i].hi;
        for (int name = 0; name < 2; ++name) {
            struct stat st = {.st_size = 33};
            error = 0;
            int rc = name ? _stat("a", &st) : _fstat(1, &st);
            if (cases[i].expected ? rc != -1 || error != cases[i].expected || st.st_size != 33
                                  : rc || st.st_size != 0x7fffffff)
                FAIL("crt stat size or errno");
        }
    }
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
