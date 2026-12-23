#include "lanbench_session.h"
#include "../diag/lanbench_core.h"
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Each foreground owns one trial and advances it once per event loop. */
static struct {
    KernelAPI *api;
    u8 *buf;
    int fd, out, reading, active, result, mode, version, started;
    unsigned limit, bytes, seconds;
    u32 crc, hz;
    uint64_t start, elapsed, probe[13];
} lb;

static uint64_t lb_now(void)
{
    u32 lo, hi;
    if (lb.api->sys_time_now(&lo, &hi)) { lb.result = LB_CLOCK; return 0; }
    return ((uint64_t)hi << 32) | lo;
}

static void lb_finish(void)
{
    if (lb.out >= 0) lb.api->sys_close(lb.out);
    if (lb.fd >= 0) lb.api->sys_close(lb.fd);
    lb.elapsed = lb_now() - lb.start;
    if (!lb.started && !lb.api->kdebug_call(LANBENCH_STOP, NULL, 0))
        lb.version = lb.api->kdebug_call(LANBENCH_READ, lb.probe, sizeof(lb.probe));
    free(lb.buf);
    lb.active = 0;
}

void lanbench_step(void)
{
    if (!lb.active) return;
    if (lb.mode == 3) {
        uint64_t elapsed = lb_now() - lb.start;
        if (!lb.result && elapsed < (uint64_t)lb.seconds * 1000000) return;
    } else if (!lb.result) {
        int got = file_transfer(lb.api, lb.fd, lb.reading, lb.limit - lb.bytes,
                                lb.buf, &lb.result);
        file_check(got, lb.reading, lb.buf, &lb.crc, &lb.bytes, &lb.result);
        file_save(lb.api, lb.out, got, lb.buf, &lb.result);
        if (!lb.result && lb.bytes < lb.limit) return;
        if (!lb.result && lb.reading && lb.api->sys_read(lb.fd, lb.buf, 1) != 0)
            lb.result = LB_TAIL;
    }
    lb_finish();
}

/* The arguments after "lanstim begin " is private to the foreground benchmark driver. */
int lanbench_start(KernelAPI *api, const char *args)
{
    if (lb.active) return -1;
    int op;
    if (!strncmp(args, "read ", 5)) { op = 4; args += 5; }
    else if (!strncmp(args, "write ", 6)) { op = 5; args += 6; }
    else if (!strncmp(args, "baseline ", 9)) { op = 3; args += 9; }
    else return -1;
    unsigned count = 0;
    while (*args >= '0' && *args <= '9') {
        unsigned digit = (unsigned)(*args++ - '0');
        if (count > (UINT32_MAX - digit) / 10) return -1;
        count = count * 10 + digit;
    }
    if (!count || (*args && (*args != ' ' || !args[1] || op != 4))) return -1;
    const char *dest = *args ? args + 1 : NULL;
    memset(&lb, 0, sizeof(lb));
    lb.api = api;
    lb.active = 1;
    lb.fd = lb.out = -1;
    lb.mode = op;
    lb.seconds = lb.limit = count;
    lb.reading = op == 4;
    lb.crc = initial_crc();
    if (op != 3) {
        lb.buf = malloc(32768);
        if (lb.buf) pattern(lb.buf, 32768);
        else lb.result = LB_ALLOC;
    }
    lb.started = api->kdebug_call ? api->kdebug_call(LANBENCH_START, &lb.hz, sizeof(lb.hz)) : -1;
    lb.start = lb_now();
    if (op != 3 && !lb.result) {
        int flags = KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC;
        lb.fd = api->sys_open(lb.reading ? "/host/lanbench.dat" : "/host/lanwrite.dat",
                              lb.reading ? KAPI_O_RDONLY : flags);
        if (lb.fd < 0) lb.result = LB_OPEN;
        if (!lb.result && dest) {
            lb.out = api->sys_open(dest, flags);
            if (lb.out < 0) lb.result = LB_OPEN;
        }
    }
    return 0;
}

int lanbench_report(char *buf, unsigned cap)
{
    if (lb.active || !lb.mode) return snprintf(buf, cap, "pending");
    char value[21];
    int n = snprintf(buf, cap, "trial=1 op=%u offset=0 cold=0 elapsed_us=%s empty_us=0 bytes=%u crc32=%u result=%d",
                     (unsigned)lb.mode, decimal64(value, lb.elapsed), lb.bytes,
                     (unsigned)crc32_core_final(lb.crc), lb.result);
    if (!lb.started && n >= 0 && (unsigned)n < cap)
        n += snprintf(buf+n, cap-n, "\ntick_hz=%u", (unsigned)lb.hz);
    if (lb.version == 1) {
        for (unsigned i = 0; i < 13 && n >= 0 && (unsigned)n < cap; i++)
            n += snprintf(buf+n, cap-n, "\nprobe%u=%s", i, decimal64(value, lb.probe[i]));
    }
    return n;
}

int lanbench_active(void)
{
    return lb.active;
}

void lanbench_cancel(void)
{
    if (lb.active) {
        lb.result = LB_CANCELLED;
        lb_finish();
    }
}
