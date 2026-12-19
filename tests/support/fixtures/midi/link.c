#include "sndl.h"
#include "link.h"
#include "nic.h"
#include "sys/kern/io_work.h"
#include "kstring.h"

static u32 ticks, rxlen;
static u8 rx[1536];
static const u8 mac[] = "ghijkl";
volatile u32 kctx_irq_depth;

static void transfer(int write, void *p, u32 n)
{
    while (n) {
        int rc;
        __asm__ volatile("int $0x80" : "=a"(rc) : "a"(write ? 4 : 3), "b"(write),
                         "c"(p), "d"(n) : "memory");
        if (rc <= 0) __asm__ volatile("int $0x80" :: "a"(1), "b"(2));
        p = (u8 *)p + rc;
        n -= rc;
    }
}

void *kmemcpy(void *d, const void *s, u32 n)
{
    for (u32 i = 0; i < n; ++i) ((u8 *)d)[i] = ((const u8 *)s)[i];
    return d;
}
void *kmemset(void *d, int c, u32 n)
{
    for (u32 i = 0; i < n; ++i) ((u8 *)d)[i] = c;
    return d;
}
u32 link_platform_now(void) { return ticks; }
u32 link_platform_lock(void) { return 0; }
void link_platform_unlock(u32 saved) {}
void link_platform_session(u32 generation) {}
u32 tick_clock_ms(void) { return ticks * 10; }
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_take(u32 share, u32 tail) { return 1; }
int host_mailbox_put(u32 gen, u16 svc, u16 kind, const void *p, u16 n, int alive) { return 0; }
struct perf_info net_perf(void) { return (struct perf_info){ .deadline = { PERF_TICKS, LINK_RTO_TICKS } }; }
int net_mac(u8 out[6]) { kmemcpy(out, mac, 6); return 0; }
u32 net_rx_credit_bytes(void) { return 16384; }
u32 net_rx_queued(u16 protocol) { return !!rxlen; }
int net_rx_take(u16 protocol, void *p, u32 cap, u32 *len)
{
    if (!rxlen || rxlen > cap) return -1;
    kmemcpy(p, rx, rxlen);
    *len = rxlen;
    rxlen = 0;
    return 0;
}
int net_rx_take_match(u16 protocol, int (*match)(const u8 *, u32),
                      void *p, u32 cap, u32 *len)
{
    if (!rxlen || !match(rx, rxlen)) return OS32_ERR_AGAIN;
    return net_rx_take(protocol, p, cap, len);
}
int io_slice_take(struct io_slice *slice)
{
    if (slice->units >= slice->max_units) return 0;
    slice->units++;
    return 1;
}
int net_tx(const void *p, u32 n)
{
    transfer(1, &n, 4);
    transfer(1, (void *)p, n);
    return 0;
}

static i32 other = -1;
static i32 step(void)
{
    u32 end = 0;
    transfer(1, &end, 4);
    transfer(0, &rxlen, 4);
    transfer(0, rx, rxlen);
    ticks++;
    link_tick();
    if (link_no_slots && other >= 0) {
        const u8 *data;
        if (link_host_read_stage(other, 4, &data, 1) == 4) {
            link_host_close(other, 1);
            other = -1;
        }
    }
    return 0;
}
static i32 start(const char *p, u32 n) { return link_host_open(p, n, 1); }
static i32 poll(i32 h, u32 *s, u32 *n) { return link_host_status(h, s, n, 1); }
static i32 release(i32 h) { return link_host_close(h, 1); }
static i32 read_body(i32 h, void *p, u32 n)
{
    const u8 *data;
    i32 rc = link_host_read_stage(h, n, &data, 1);
    if (rc > 0) kmemcpy(p, data, rc);
    return rc;
}
static KernelAPI api = {.get_tick = link_platform_now, .sys_yield = step, .host_open = start,
                        .host_status = poll, .host_read = read_body, .host_close = release};
KernelAPI *sound_api = &api;

static int test(void)
{
    u32 h, s, n;
    link_init(mac);
    while (ticks < 120) step();
    if (sndl_midi_open(0, &h)) return 1;
    other = start("os32.midi PROBE", 15);
    if (other < 0) return 1;
    while (poll(other, &s, &n) == OS32_ERR_AGAIN && ticks < 180) step();
    if (s != 200 || n != 4 || sndl_midi_short(h, 0x643c90, 0)) return 1;
    if (other >= 0 || !link_no_slots) return 1;
    for (int i = 0; i < 8; ++i) step();
    link_host_owner_exit(1);
    for (int i = 0; i < 180; ++i) step();
    return 0;
}
void _start(void)
{
    int rc = test();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
