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
    uint64_t elapsed, overhead;
    uint64_t probe[13];
    int result, started, version;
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

static char *decimal64(char buf[21], uint64_t value)
{
    char *p = buf + 20;
    *p = 0;
    do {
        *--p = '0' + value % 10;
        value /= 10;
    } while (value);
    return p;
}

static void report_trial(const struct sample *s)
{
    char elapsed[21], overhead[21];
    printf("trial=%u op=%u offset=%u cold=%u elapsed_us=%s empty_us=%s bytes=%u crc32=%u result=%d\n",
           s->trial, s->op, s->offset, s->cold, decimal64(elapsed, s->elapsed),
           decimal64(overhead, s->overhead), s->bytes, s->crc, s->result);
}

static int bench_op(unsigned op, void *buf, unsigned size)
{
    return bench_api->kdebug_call ? bench_api->kdebug_call(op, buf, size) : -1;
}

static void probe_frequency(void)
{
    u32 hz;
    if (!bench_op(LANBENCH_START, &hz, sizeof(hz))) {
        bench_op(LANBENCH_STOP, 0, 0);
        printf("tick_hz=%u\n", (unsigned)hz);
    } else puts("tick_hz=missing");
}

static void probe_begin(struct sample *s)
{
    s->started = bench_op(LANBENCH_START, 0, 0);
}

static void probe_finish(struct sample *s)
{
    int stopped = bench_op(LANBENCH_STOP, 0, 0);
    int version = bench_op(LANBENCH_READ, s->probe, sizeof(s->probe));
    if (!s->started && !stopped) s->version = version;
}

static void report(const struct sample *s)
{
    static const char *const names[] = {"elapsed_us", "frames", "dispatch_cycles",
        "handoff_cycles", "copy_nic_cycles", "copy_link_cycles", "copy_save_cycles",
        "rx_irq", "tx_irq", "max_no_yield_us", "idle_us", "irq_us", "fg_us"};
    report_trial(s);
    if (s->version != 1) {
        puts("READ=missing");
        return;
    }
    printf("READ=1");
    for (unsigned i = 0; i < 13; ++i) {
        char buf[21];
        printf(" %s=%s", names[i], decimal64(buf, s->probe[i]));
    }
    puts("");
}

static void pattern(u8 *buf, unsigned size)
{
    for (unsigned i = 0; i < size; ++i) buf[i] = (u8)i;
}

/* One foreground step for the CLI and the later shell event loops. */
static void file_chunk(int fd, int out, int reading, unsigned remaining,
                       u8 *buf, u32 *crc, struct sample *s)
{
    unsigned n = remaining;
    if (n > CHUNK) n = CHUNK;
    int got = reading ? bench_api->sys_read(fd, buf, n) : bench_api->sys_write(fd, buf, n);
    s->result = transfer_result(got, n, reading);
    if (got > 0) {
        *crc = crc32_core_update(*crc, buf, got);
        s->bytes += got;
        if (reading && !s->result) {
            for (int i = 0; i < got; ++i)
                if (buf[i] != (u8)i) { s->result = LB_CONTENT; break; }
        }
        if (!s->result && out >= 0)
            s->result = transfer_result(bench_api->sys_write(out, buf, n), n, 0);
    }
}

static void file_trial(const struct options *o, struct sample *s)
{
    int reading = o->mode == READ;
    u8 *buf = malloc(CHUNK);
    if (!buf) { s->result = LB_ALLOC; return; }
    pattern(buf, CHUNK);
    u32 crc = initial_crc();
    probe_begin(s);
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
        file_chunk(fd, out, reading, o->bytes - s->bytes, buf, &crc, s);
        if (!s->result && s->bytes < o->bytes) bench_api->sys_yield();
    }
    if (!s->result && reading && bench_api->sys_read(fd, buf, 1) != 0) s->result = LB_TAIL;
    if (out >= 0) bench_api->sys_close(out);
    if (fd >= 0) bench_api->sys_close(fd);
    uint64_t end = now(s);
    probe_finish(s);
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
    probe_begin(s);
    start = now(s);
    for (volatile unsigned i = 0; i < passes; ++i) {
        if (!s->op) memcpy(b, a, size);
        else s->crc = crc32_core_final(crc32_core_update(initial_crc(), a, size));
        __asm__ volatile("" ::: "memory");
    }
    uint64_t elapsed = now(s) - start;
    probe_finish(s);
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
        report(&s);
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
    struct options o = {"/host/lanbench.bin", "lanbench.out", 5, 4194304, 10, MICRO, 0};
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
    probe_frequency();
    if (o.mode == MICRO) return micro(o.repeat);
    int failed = 0;
    for (unsigned i = 0; i < o.repeat; ++i) {
        struct sample s = {.trial=i+1, .op=o.mode+1};
        if (o.mode == BASELINE) {
            probe_begin(&s);
            uint64_t start = now(&s);
            while (!s.result && s.elapsed < (uint64_t)o.seconds*1000000) {
                bench_api->sys_yield();
                uint64_t end = now(&s);
                if (!s.result) s.elapsed = end - start;
            }
            probe_finish(&s);
        } else file_trial(&o, &s);
        report(&s);
        failed |= s.result;
    }
    return !!failed;
}
