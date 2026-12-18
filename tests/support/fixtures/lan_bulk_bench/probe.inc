/* LAN_BULK_DESIGN 追記 2026-12-19 §7 M0・N5. */
/* Freestanding like the gfx2 host probes: CI hosts have no 32-bit libc headers. */
#include <stddef.h>
void *memcpy(void *d, const void *s, size_t n)
{ unsigned char *o = d; const unsigned char *i = s; while (n--) *o++ = *i++; return d; }
void *memset(void *d, int c, size_t n)
{ unsigned char *o = d; while (n--) *o++ = (unsigned char)c; return d; }
static int memcmp(const void *a, const void *b, size_t n)
{ const unsigned char *x = a, *y = b; for (; n; n--, x++, y++) if (*x != *y) return *x - *y; return 0; }
#define IO_H
#define __KSTRING_H
#define kmemcpy memcpy
static unsigned irq_save(void) { return 0; }
static void irq_restore(unsigned flags) { (void)flags; }
#include "sys/kern/kdebug/bulk_probe.c"

static ticks clock_ticks;
ticks platform_bench_ticks(void) { return clock_ticks; }
u32 platform_bench_hz(void) { return 2000000; }

static int probe_main(void)
{
    ticks result[13];
    if (bulk_call(LANBENCH_START, 0, 0)) return 1;
    if (bulk_call(LANBENCH_READ, result, sizeof(result)) >= 0) return 2;
    clock_ticks = 10;
    ticks start = bulk_stamp();
    ticks copy = bulk_stamp();
    clock_ticks = 20;
    bulk_irq(1);
    bulk_count(BP_RX_IRQ);
    bulk_count(BP_TX_IRQ);
    clock_ticks = 24;
    ticks handoff = bulk_stamp();
    clock_ticks = 30;
    bulk_irq(1);
    clock_ticks = 46;
    bulk_irq(0);
    clock_ticks = 54;
    bulk_end(BP_HANDOFF, handoff);
    clock_ticks = 60;
    bulk_irq(0);
    clock_ticks = 64;
    bulk_end(BP_SAVE_COPY, copy);
    clock_ticks = 70;
    bulk_end(BP_DISPATCH, start);
    bulk_count(BP_FRAMES);
    bulk_yield();
    clock_ticks = 80;
    start = bulk_stamp();
    clock_ticks = 100;
    bulk_end(BP_IDLE, start);
    if (bulk_call(LANBENCH_STOP, 0, 0)) return 3;
    if (bulk_call(LANBENCH_READ, result, 103) != OS32_ERR_INVAL) return 4;
    clock_ticks = 200;
    if (bulk_call(LANBENCH_READ, result, sizeof(result)) != 1) return 5;
    const ticks expected[13] = {50,1,20,14,0,0,14,1,1,15,10,20,20};
    if (memcmp(result, expected, sizeof(result))) return 6;
    return (result[BP_IRQ] + result[BP_FG]) * 100 / result[BP_ELAPSED] != 80;
}

void _start(void)
{
    int rc = probe_main();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    for (;;) {}
}
