#include "os32api.h"
#include "lanbench_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>

enum { MICRO, SINK, BASELINE, READ, WRITE, CHUNK = 32768, LARGE = 2097152 };
static const char *const modes[] = {"micro", "sink", "baseline", "read", "write"};
struct options {
    const char *path, *dest;
    unsigned repeat, bytes, seconds;
    int mode, save;
};
struct sample {
    unsigned trial, bytes, crc, op, offset, cold;
    uint64_t elapsed, overhead, check;
    int result;
};

static KernelAPI *bench_api;

static uint64_t now(struct sample *s)
{
    u32 lo, hi;
    if (bench_api->sys_time_now(&lo, &hi)) {
        s->result = LB_CLOCK;
        return 0;
    }
    return ((uint64_t)hi << 32) | lo;
}

static void report_trial(const struct sample *s)
{
    char elapsed[21], overhead[21];
    printf("trial=%u op=%u offset=%u cold=%u elapsed_us=%s empty_us=%s bytes=%u crc32=%u result=%d",
           s->trial, s->op, s->offset, s->cold, os32_decimal64(elapsed, s->elapsed),
           os32_decimal64(overhead, s->overhead), s->bytes, s->crc, s->result);
    /* elapsed_us includes checking the contents. transfer_us and Bps do not. */
    if (s->check && s->elapsed > s->check) {
        uint64_t transfer = s->elapsed - s->check;
        char rate[21];
        printf(" check_us=%s transfer_us=%s Bps=%s", os32_decimal64(overhead, s->check),
               os32_decimal64(elapsed, transfer), os32_decimal64(rate, (uint64_t)s->bytes * 1000000 / transfer));
    }
    puts("");
}

static void file_trial(const struct options *o, struct sample *s)
{
    int reading = o->mode == READ;
    /* Reads fill the whole buffer before the check, so read-ahead gains nothing. */
    u8 *buf = malloc(reading ? o->bytes : CHUNK);
    if (!buf) { s->result = LB_ALLOC; return; }
    if (!reading) pattern(buf, CHUNK);
    u32 crc = initial_crc();
    unsigned filled = 0;
    uint64_t start = now(s);
    int flags = KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC;
    int fd = bench_api->sys_open(o->mode == SINK ? o->dest : o->path, reading ? KAPI_O_RDONLY : flags);
    int out = -1;
    if (fd < 0) s->result = LB_OPEN;
    if (!s->result && reading && o->save) {
        out = bench_api->sys_open(o->dest, flags);
        if (out < 0) s->result = LB_OPEN;
    }
    while (!s->result && s->bytes < o->bytes) {
        u8 *at = buf + (reading ? s->bytes : 0);
        int got = file_transfer(bench_api, fd, reading, o->bytes - s->bytes, at, &s->result);
        file_save(bench_api, out, got, at, &s->result);
        if (reading && got > 0) s->bytes += got;
        if (!reading) {
            uint64_t checking = now(s);
            file_check(got, 0, buf, &crc, &s->bytes, &s->result);
            s->check += now(s) - checking;
        }
        if (!s->result && s->bytes < o->bytes) bench_api->sys_yield();
    }
    u8 tail;
    if (!s->result && reading && bench_api->sys_read(fd, &tail, 1) != 0) s->result = LB_TAIL;
    if (reading) {
        uint64_t reading_done = now(s);
        file_check(s->bytes, 1, buf, &crc, &filled, &s->result);
        s->check = now(s) - reading_done;
    }
    if (out >= 0) bench_api->sys_close(out);
    if (fd >= 0) bench_api->sys_close(fd);
    uint64_t end = now(s);
    if (end >= start) s->elapsed = end - start;
    s->crc = crc32_core_final(crc);
    free(buf);
}

static volatile u8 touched;
static void scan(const u8 *buf, unsigned size)
{
    for (unsigned i = 0; i < size; i += 64) touched ^= buf[i];
}

static u8 *aligned_buffer(void *base)
{
    return (u8 *)(((uintptr_t)base + 63) & ~(uintptr_t)63);
}

static void micro_trial(u8 *a, unsigned size, struct sample *s)
{
    u8 *b = a + LARGE;
    pattern(a, size);
    memset(b, 0, LARGE);
    /* Each trial times one pass over size bytes. */
    unsigned passes = 1;
    uint64_t start = now(s);
    for (volatile unsigned i = 0; i < passes; ++i)
        __asm__ volatile("" ::: "memory");
    s->overhead = now(s) - start;
    if (s->cold) scan(b, LARGE);
    else {
        scan(a, size);
        if (!s->op) scan(b, size);
    }
    start = now(s);
    for (volatile unsigned i = 0; i < passes; ++i) {
        if (!s->op) memcpy(b, a, size);
        else s->crc = crc32_core_final(crc32_core_update(initial_crc(), a, size));
        __asm__ volatile("" ::: "memory");
    }
    uint64_t elapsed = now(s) - start;
    if (!s->result) s->elapsed = elapsed > s->overhead ? elapsed - s->overhead : 0;
    s->bytes = size;
    if (!s->op) {
        if (memcmp(a, b, size)) s->result = LB_CONTENT;
        s->crc = crc32_core_final(crc32_core_update(initial_crc(), b, size));
    }
    if (s->crc != (size == LARGE ? 0xf2a904a4u : 0xb70b4c26u))
        s->result = LB_CONTENT;
}

static int micro(unsigned repeat)
{
    /* Alignment and the one-byte offset apply to the whole pair. */
    void *base = malloc(2 * LARGE + 64);
    const unsigned sizes[] = {1024, LARGE};
    int failed = 0;
    for (unsigned index = 0; index < 2; ++index)
    for (unsigned op = 0; op < 2; ++op)
    for (unsigned offset = 0; offset < 2; ++offset)
    for (unsigned cold = 0; cold < 2; ++cold)
    for (unsigned t = 0; t < repeat; ++t) {
        struct sample s = {.trial=t+1, .op=op, .offset=offset, .cold=cold};
        if (base) micro_trial(aligned_buffer(base) + offset, sizes[index], &s);
        else s.result = LB_ALLOC;
        report_trial(&s);
        failed |= s.result;
    }
    free(base);
    return !!failed;
}

static int positive(const char *word, unsigned *value)
{
    unsigned n = 0;
    while (*word) {
        unsigned digit = (unsigned)(*word++ - '0');
        if (digit > 9 || n > (UINT_MAX-digit)/10) return 0;
        n = n*10 + digit;
    }
    *value = n;
    return n != 0;
}

int main(int argc, char **argv, KernelAPI *api)
{
    struct options o = {"/host/lanbench.dat", "lanbench.out", 5, 4194304, 10, MICRO, 0};
    bench_api = api;
    if (argc < 2 || !strcmp(argv[1], "--help")) {
        puts("lanbench micro|sink|baseline|read|write [--path P] [--dest D] [--repeat N] [--bytes B] [--seconds S]");
        puts("--dest must be a different file from --path");
        return argc < 2 ? 2 : 0;
    }
    while (o.mode <= WRITE && strcmp(argv[1], modes[o.mode])) ++o.mode;
    if (o.mode > WRITE) return 2;
    for (int i = 2; i < argc; i += 2) {
        if (i+1 == argc) return 2;
        const char *key = argv[i], *v = argv[i+1];
        if (!strcmp(key, "--dest")) { o.dest = v; o.save = 1; }
        else if (!strcmp(key, "--path")) o.path = v;
        else if (!strcmp(key, "--bytes")) { if (!positive(v, &o.bytes)) return 2; }
        else if (!strcmp(key, "--seconds")) { if (!positive(v, &o.seconds)) return 2; }
        else if (!strcmp(key, "--repeat")) { if (!positive(v, &o.repeat)) return 2; }
        else return 2;
    }
    if (o.mode == MICRO) return micro(o.repeat);
    int failed = 0;
    for (unsigned i = 0; i < o.repeat; ++i) {
        struct sample s = {.trial=i+1, .op=o.mode+1};
        if (o.mode == BASELINE) {
            uint64_t start = now(&s);
            while (!s.result && s.elapsed < (uint64_t)o.seconds*1000000) {
                bench_api->sys_yield();
                uint64_t end = now(&s);
                if (!s.result) s.elapsed = end - start;
            }
        } else file_trial(&o, &s);
        report_trial(&s);
        failed |= s.result;
    }
    return !!failed;
}
