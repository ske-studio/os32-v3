#define main guest_main
#include "userland/diag/lanbench.c"
#undef main
#include "userland/shell/lanbench_session.c"

static uint64_t clock_us = UINT32_MAX - 100;
static unsigned calls;
static int measuring;
static int clock_read(u32 *lo, u32 *hi)
{
    clock_us += measuring && ++calls % 8 == 0 ? 350 : 100;
    *lo = clock_us;
    *hi = clock_us >> 32;
    return 0;
}

enum { NORMAL, SHORT_READ, PARTIAL_WRITE, CORRUPT };
static int fault;
static int fake_open(const char *path, int flags) { return 1; }
static int fake_read(int fd, void *data, unsigned n)
{
    if (n == 1) return 0;
    clock_us += 40;
    pattern(data, n);
    if (fault == CORRUPT) ((u8 *)data)[n-1] ^= 1;
    return fault == SHORT_READ ? n-1 : n;
}
static int fake_write(int fd, const void *data, unsigned n)
{
    clock_us += 40;
    return fault == PARTIAL_WRITE ? n-1 : n;
}
static void fake_close(int fd) { clock_us += 500; }

static int yield(void) { clock_us += 1000000; return 0; }

int main(void)
{
    KernelAPI api = {.sys_time_now=clock_read, .sys_yield=yield, .sys_open=fake_open, .sys_close=fake_close,
                     .sys_read=fake_read, .sys_write=fake_write};
    bench_api = &api;
    struct sample s = {0};
    if (now(&s) != UINT32_MAX || now(&s) != (uint64_t)UINT32_MAX + 100) return 1;
    if (crc32_core_final(crc32_core_update(initial_crc(), "123456789", 9)) != 0xcbf43926)
        return 2;
    if (transfer_result(3, 4, 1) != LB_READ || transfer_result(3, 4, 0) != LB_WRITE ||
        transfer_result(-1, 1, 1) != LB_READ || transfer_result(4, 4, 0) != LB_OK)
        return 3;
    const int expected[] = {LB_OK, LB_READ, LB_WRITE, LB_CONTENT};
    for (fault = NORMAL; fault <= CORRUPT; ++fault) {
        struct options o = {.mode=READ, .save=1, .bytes=1024};
        struct sample file = {0};
        file_trial(&o, &file);
        /* The read and the save count as transfer. Short reads are not saved.
         * The contents are checked after the save. */
        unsigned io = fault == SHORT_READ ? 40 : 80;
        if (file.elapsed != 1300 + io || file.check != 100 || file.result != expected[fault]) return 4;
    }
    fault = NORMAL;
    /* Several reads are followed by one check of all the bytes. */
    struct options whole = {.mode=READ, .bytes=65536};
    struct sample file = {0};
    file_trial(&whole, &file);
    u8 *all = malloc(65536);
    pattern(all, 65536);
    if (file.result || file.bytes != 65536 || file.check != 100 ||
        file.crc != crc32_core_final(crc32_core_update(initial_crc(), all, 65536))) return 14;
    free(all);
    if (lanbench_start(&api, "read 65537") || !lb.active) return 5;
    lanbench_step();
    if (!lb.active || lb.bytes != 32768) return 6;
    lanbench_step();
    if (!lb.active || lb.bytes != 65536) return 7;
    lanbench_step();
    if (lb.active || lb.result != LB_READ) return 8; /* Short final read. */
    if (lanbench_start(&api, "write 65537")) return 9;
    lanbench_step();
    lanbench_step();
    lanbench_step();
    if (lb.active || lb.result || lb.bytes != 65537) return 10;
    if (lanbench_start(&api, "baseline 1")) return 11;
    lanbench_cancel();
    if (lb.active || lb.result != LB_CANCELLED) return 12;
    char *modes[] = {"baseline", "read", "write"};
    for (unsigned i = 0; i < 3; ++i) {
        char *argv[] = {"lanbench", modes[i], "--repeat", "1", "--bytes", "256", "--seconds", "1"};
        if (guest_main(8, argv, &api)) return 13;
    }
    measuring = 1;
    return micro(1);
}
