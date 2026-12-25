/* LAN_BULK_DESIGN §5 G1: bounded shared handoff and link timers.
 * LAN_OPERATOR_DESIGN AC-NET-3: 200 ms from NIC acceptance. */
#include "sys/net/link.c"
#include "sys/net/nic_rx.h"
#include "sys/net/rx_work.h"
#include "sys/kern/io_work.h"
#include "io.h"

#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)

unsigned model_if = 1;
volatile u32 kctx_irq_depth;
static u32 now, frames, sent, begin_units;
static u32 rx_at_release;
static u8 last_op;
static int expire_after_device;
static const struct io_desc *provider;
static const u8 local[ETH_ALEN] = {2, 0, 0, 0, 0, 1};
static const u8 peer[ETH_ALEN] = {2, 0, 0, 0, 0, 2};

u32 link_platform_now(void) { return now; }
int io_clock_us(u32 *lo, u32 *hi) { *lo = now * 10000; *hi = 0; return 0; }
u32 link_platform_lock(void) { return irq_save(); }
void link_platform_unlock(u32 f) { irq_restore(f); }
int link_platform_tick_register(void (*fn)(void)) { return 0; }
int io_register(const struct io_desc *d) { provider = d; return 0; }
void idle_work_run(void) {}
void io_request(u32 id) {}
int io_slice_begin(struct io_slice *s, u32 us, u32 n)
{
    s->units = 0;
    s->max_units = begin_units = n;
    return 0;
}
int io_slice_limit(struct io_slice *s, u32 us, u32 n)
{
    if (s->max_units > n) s->max_units = n;
    return 0;
}
int io_slice_take(struct io_slice *s)
{
    if (s->units >= s->max_units) return 0;
    s->units++;
    return 1;
}
u32 tick_clock_ms(void) { return now * 10; }
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_peek(u32 share, u32 tail) { return 1; }
int tick_budget_take(u32 share, u32 tail) { return 1; }
void console_printf(u8 attr, const char *fmt, ...) {}
int host_mailbox_put(u32 gen, u16 svc, u16 kind, const void *p, u16 n, int alive) { return 0; }

static void mac(u8 *out) { kmemcpy(out, local, ETH_ALEN); }
static u32 credit(void) { return LINK_STREAM_BUF; }
static int transmit(const void *p, u32 n)
{
    sent++;
    last_op = ((const u8 *)p)[ETH_HLEN + LINK_OFF_OP];
    if (last_op == LINK_OP_RELEASE) rx_at_release = link_rx_frames;
    return 0;
}
static int service(struct io_slice *s)
{
    if (expire_after_device) io_slice_take(s);
    return IO_WAIT;
}
static int receive(void *p, u32 cap, u32 *len)
{
    if (frames == 32) return OS32_ERR_AGAIN;
    frames++;
    kmemset(p, 0, 64);
    if (expire_after_device) {
        u8 *f = p, *h = f + ETH_HLEN;
        kmemcpy(f, local, ETH_ALEN);
        kmemcpy(f + ETH_ALEN, peer, ETH_ALEN);
        f[ETH_TYPE_OFF] = LINK_ETHERTYPE >> 8;
        f[ETH_TYPE_OFF + 1] = LINK_ETHERTYPE & 255;
        h[LINK_OFF_OP] = LINK_OP_ACK;
        le_write16(h + LINK_OFF_SESS, link_sess);
        le_write16(h + LINK_OFF_EPOCH, link_epoch);
        /* An unrelated ACK must still be consumed before expiry. */
    }
    *len = 64;
    return 0;
}
static const struct NetNicOps nic = {
    transmit, receive, mac, 0, credit, service
};

static int scans(void)
{
    struct io_slice s;
    frames = 0;
    CHECK(net_nic_poll_once() == IO_MORE && frames == 8 && begin_units == 8);
    frames = 0;
    io_slice_begin(&s, 500, 8);
    CHECK(net_rx_batch_begin_slice(&s));
    net_rx_batch_demux();
    net_rx_batch_demux();
    net_rx_batch_end();
    CHECK(frames == 8);
    frames = 0;
    io_slice_begin(&s, 500, 32);
    provider->step(0, &s);
    CHECK(frames == 8 && s.max_units == 8);
    frames = 0;
    net_rx_demux(&nic, local, 0);
    CHECK(frames == 8);
    return 0;
}

static int deadline(int h)
{
    struct link_handle *e = &link_h[h];
    u32 before = sent;
    now = e->last_tx_tick + 19;
    link_timer_step(LINK_ONE);
    link_tx_kick();
    CHECK(sent == before);
    now++;
    link_timer_step(LINK_ONE);
    link_tx_kick();
    CHECK(sent == before + 1 && last_op == LINK_OP_REQUEST && e->last_tx_tick == now);
    e->req_acked = 1;
    e->last_rx_tick = now;
    now++;
    before = sent;
    CHECK(link_host_write(h, "x", 1, 1) == 1 && sent == before + 1 && last_op == LINK_OP_WDATA);
    before = sent;
    now += 19;
    link_timer_step(LINK_ONE);
    link_tx_kick();
    CHECK(sent == before);
    now++;
    link_timer_step(LINK_ONE);
    link_tx_kick();
    CHECK(sent == before + 1 && last_op == LINK_OP_WDATA && e->last_tx_tick == now);
    return 0;
}

int main(void)
{
    CHECK(!net_bind(&nic));
    link_state = LINK_S_UP;
    link_hs_due = 0;
    link_sess = 3;
    link_epoch = 4;
    kmemcpy(link_peer_mac, peer, ETH_ALEN);
    int rc = scans();
    if (rc) return rc;
    int h = link_host_open("ECHO 1", 6, 1);
    CHECK(h >= 0 && sent == 1 && last_op == LINK_OP_REQUEST);
    if ((rc = deadline(h))) return rc;
    net_unbind();
    CHECK(!net_bind(&nic));
    link_state = LINK_S_UP;
    link_hs_due = 0;
    link_sess = 3;
    link_epoch = 4;
    kmemcpy(link_peer_mac, peer, ETH_ALEN);
    sent = 0;
    h = link_host_open("ECHO 1", 6, 1);
    CHECK(h >= 0 && sent == 1);
    now += LINK_HOST_SILENCE_TICKS + 1;
    link_notify_session(link_sess, link_epoch, 0, 0, 0);
    struct io_slice slice = { .max_units = 1 };
    expire_after_device = 1;
    frames = 0;
    u32 received = link_rx_frames;
    provider->step(0, &slice);
    CHECK(slice.units == 1 && frames == 1 && link_rx_frames == received + 1 &&
          !net_rx_queued(NET_RX_LINK));
    CHECK(link_h[h].state == LINK_H_STALE && link_h[h].rel_tries == 1 &&
          !link_h[h].rel_due && sent == 3 && rx_at_release == received + 1);
    net_unbind();
    return 0;
}
