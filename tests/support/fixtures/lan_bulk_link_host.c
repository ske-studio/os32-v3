/* LAN_BULK_DESIGN 欠けの補い 5. One command per foreground turn. */
#include "sys/net/link.c"
#include "io.h"

unsigned model_if = 1;
volatile u32 kctx_irq_depth;
static u32 us, queued;
#ifndef SFS_SCOPE_MODEL
static u32 refuse;
#endif
static u8 frame[ETH_HLEN + LINK_HDR_LEN + LINK_MAX_PAYLOAD];
static const u8 local[6] = {2,0,0,0,0,1}, peer[6] = {2,0,0,0,0,2};

u32 link_platform_lock(void) { return irq_save(); }
void link_platform_unlock(u32 flags) { irq_restore(flags); }
u32 link_platform_now(void) { return us / 10000; }
int io_clock_us(u32 *lo, u32 *hi) { *lo = us; *hi = 0; return 0; }
u32 tick_clock_ms(void) { return us / 1000; }
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_take(u32 share, u32 tail) { return 1; }
u32 net_link_free_slots(void) { return 19; }
u32 net_rx_queued(u16 protocol) { return !!queued; }
int net_rx_take(u16 protocol, void *out, u32 cap, u32 *len)
{
    if (!queued || cap < queued) return OS32_ERR_AGAIN;
    kmemcpy(out, frame, queued);
    *len = queued;
    queued = 0;
    return 0;
}
u32 net_rx_credit_bytes(void) { return 0; }
int net_mac(u8 out[6]) { kmemcpy(out, local, 6); return 0; }
struct perf_info net_perf(void) { return (struct perf_info){ .deadline = { PERF_TICKS, LINK_RTO_TICKS } }; }
int host_mailbox_put(u32 gen, u16 svc, u16 kind, const void *p, u16 n, int alive) { return 0; }

#ifndef SFS_SCOPE_MODEL
static void transfer(int write, void *p, u32 n)
{
    while (n) {
        int rc;
        __asm__ volatile("int $0x80" : "=a"(rc) : "a"(write ? 4 : 3), "b"(write),
                         "c"(p), "d"(n) : "memory");
        if (rc <= 0) __asm__ volatile("int $0x80" :: "a"(1), "b"(rc < 0 ? 2 : 0));
        p = (u8 *)p + rc;
        n -= rc;
    }
}

int net_tx(const void *p, u32 len)
{
    const u8 *h = (const u8 *)p + ETH_HLEN;
    unsigned op = h[LINK_OFF_OP];
    if (op == LINK_OP_BULK_ACK && !xb.tx_ok) op = U32_MAX;
    if (refuse) { refuse--; return OS32_ERR_AGAIN; }
    u32 msg[] = { op, le_read32(h + LINK_OFF_RID), le_read16(h + LINK_OFF_LENGTH) };
    transfer(1, msg, sizeof(msg));
    transfer(1, (u8 *)h + LINK_HDR_LEN, msg[2]);
    return 0;
}

static void enqueue(u32 op, u32 id, u32 len)
{
    u8 *h = frame + ETH_HLEN;
    kmemcpy(frame, local, 6);
    kmemcpy(frame + 6, peer, 6);
    frame[ETH_TYPE_OFF] = LINK_ETHERTYPE >> 8;
    frame[ETH_TYPE_OFF + 1] = LINK_ETHERTYPE & 255;
    h[LINK_OFF_OP] = op;
    le_write16(h + LINK_OFF_SESS, link_sess);
    le_write16(h + LINK_OFF_EPOCH, link_epoch);
    le_write32(h + LINK_OFF_RID, id);
    le_write16(h + LINK_OFF_LENGTH, len);
    transfer(0, h + LINK_HDR_LEN, len);
    queued = ETH_HLEN + LINK_HDR_LEN + len;
}

#endif
#ifndef BULK_VFS_MODEL
static u8 buf[32768];
void _start(void)
{
    link_init(local);
    link_state = LINK_S_UP;
    link_sess = 4;
    link_epoch = 7;
    link_hs_due = 0;
    kmemcpy(link_peer_mac, peer, 6);
    int h = -1, other = -1;
    for (;;) {
        u32 in[6];
        transfer(0, in, sizeof(in));
        u32 cmd = in[0], a = in[3], b = in[4], c = in[5];
        us = in[1];
        refuse = in[2];
        int step = -1;
        if (cmd == 's') {
            if (a) for (u32 i = 0; i < c; i++) buf[i] = i % 251;
            struct link_bulk_req q = { a, a, 1, "x", buf, b, c };
            h = link_bulk_start(&q);
        } else if (cmd == 'c') link_host_close(h, 0);
        else if (cmd == 'r') link_resync();
        else if (cmd == 'o') other = link_host_open("READ", 4, 1);
        else {
            if (a) enqueue(a, b, c);
            step = link_dispatch_fg(1);
        }
        u32 done = U32_MAX;
        int rc = link_bulk_poll(h, &done);
        u32 result[] = { 0, h, step, rc, done, link_next_rid,
                         other < 0 ? 0 : link_h[other].last_rx_tick };
        transfer(1, result, sizeof(result));
        if (!rc) transfer(1, buf, done);
    }
}
#endif
