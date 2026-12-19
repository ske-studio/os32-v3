/* 期待の出所: LAN_BULK_DESIGN §3・追記 2026-12-19 (E0・N3)・確定 (E0a) */
#include "sys/net/link.c"
#include "sys/net/nic_rx.h"
#include "sys/net/rx_work.h"
#include "io.h"

unsigned model_if = 1;
static u32 now, sent, received;
static int rx_budget = 1;
static const u8 ops[] = { 12, LINK_OP_DATA, LINK_OP_ACK, LINK_OP_WDATA,
                          LINK_OP_STATUS };
static const u8 local[ETH_ALEN] = {2, 0, 0, 0, 0, 1};
static const u8 peer[ETH_ALEN] = {2, 0, 0, 0, 0, 2};
enum { SESSION = 3, EPOCH = 4, REQUEST = 5 };

u32 link_platform_lock(void) { return irq_save(); }
void link_platform_unlock(u32 flags) { irq_restore(flags); }
u32 link_platform_now(void) { return now; }
u32 tick_clock_ms(void) { return now * 10; }
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_take(u32 share, u32 tail) { return tail != NET_TAIL_RX_US || rx_budget; }
int tick_budget_peek(u32 share, u32 tail) { return 1; }
int rx_work_take(struct rx_work_budget *b) { return 1; }
void net_rx_schedule(void) {}
void net_rx_note(void) {}
int net_nic_poll_once(void) { return 0; }
u32 net_rx_credit_bytes(void) { return 0; }
int net_tx(const void *frame, u32 len) { sent++; return 0; }
int host_mailbox_put(u32 gen, u16 svc, u16 kind, const void *p, u16 n, int alive)
{
    return 0;
}

int io_slice_take(struct io_slice *slice)
{
    if (slice->units == slice->max_units) return 0;
    slice->units++;
    return 1;
}

static int receive(void *out, u32 cap, u32 *len)
{
    u8 *frame = out;
    if (received == sizeof(ops)) return OS32_ERR_AGAIN;
    *len = ETH_HLEN + LINK_HDR_LEN;
    kmemset(frame, 0, *len);
    kmemcpy(frame, local, ETH_ALEN);
    kmemcpy(frame + ETH_ALEN, peer, ETH_ALEN);
    frame[ETH_TYPE_OFF] = LINK_ETHERTYPE >> 8;
    frame[ETH_TYPE_OFF + 1] = LINK_ETHERTYPE & 255;
    frame[ETH_HLEN + LINK_OFF_OP] = ops[received++];
    if (frame[ETH_HLEN + LINK_OFF_OP] == LINK_OP_ACK) {
        le_write16(frame + ETH_HLEN + LINK_OFF_SESS, SESSION);
        le_write16(frame + ETH_HLEN + LINK_OFF_EPOCH, EPOCH);
        le_write32(frame + ETH_HLEN + LINK_OFF_RID, REQUEST);
    }
    return 0;
}

#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
int main(void)
{
    const struct NetNicOps nic = { .rx = receive };
    struct rx_work_budget budget = {0};
    u8 out[ETH_HLEN + LINK_HDR_LEN];
    u32 len;
    struct io_slice slice = { .max_units = 1 };
    link_init(local);
    now = 21;
    CHECK(link_fg_enter());
    CHECK(link_dispatch_fg(&slice) == IO_MORE && !slice.units);
    CHECK(link_last_fg_jiffy() == 0 && !sent && link_busy);
    link_fg_leave();
    slice.max_units = 0;
    CHECK(link_dispatch_fg(&slice) == IO_MORE && !slice.units && !sent);
    CHECK(!link_last_fg_jiffy() && link_irq_rescue_due(now));
    slice.max_units = 1;
    CHECK(link_dispatch_fg(&slice) == IO_DONE && slice.units == 1 && sent == 1);
    CHECK(link_last_fg_jiffy() == now);
    now++;
    CHECK(link_dispatch_fg(&slice) == IO_WAIT && link_last_fg_jiffy() == now);
    /* No peer answers. FG arms a HELLO retry, then repeatedly has no TX budget. */
    now += LINK_RTO_TICKS;
    slice.units = 0;
    CHECK(link_dispatch_fg(&slice) == IO_MORE && link_last_fg_jiffy() == now);
    CHECK(link_retransmits == 1 && sent == 1);
    u32 retry = now;
    for (unsigned age = 1; age <= 10; age++) {
        now = retry + age;
        CHECK(link_dispatch_fg(&slice) == IO_MORE && sent == 1);
        CHECK(link_last_fg_jiffy() == retry && link_irq_rescue_due(now) == (age == 10));
    }
    link_irq_rescue_tick();
    CHECK(sent == 2 && link_last_fg_jiffy() == retry);
    CHECK(link_dispatch_fg(&slice) == IO_WAIT && link_last_fg_jiffy() == now);
    u32 fg_time = now;
    CHECK(!link_irq_rescue_due(now + 9) && link_irq_rescue_due(now + 10));
    CHECK(net_rx_demux_budget(&nic, local, 0, &budget) == sizeof(ops));
    CHECK(link_fg_enter());
    CHECK(!link_irq_rescue_due(now + 10));
    link_irq_rescue_tick();
    CHECK(net_rx_queued(NET_RX_LINK) == sizeof(ops));
    link_fg_leave();
    link_h[0].state = LINK_H_SENT;
    now = LINK_HOST_SILENCE_TICKS;
    rx_budget = 0;
    link_irq_rescue_tick();
    CHECK(net_rx_queued(NET_RX_LINK) == sizeof(ops) && sent == 3);
    CHECK(link_h[0].state == LINK_H_STALE && link_deadline[0].expired);
    CHECK(link_last_fg_jiffy() == fg_time);
    now += LINK_RTO_TICKS;
    link_irq_rescue_tick();
    CHECK(sent == 4 && link_retransmits == 3);
    link_state = LINK_S_UP;
    link_sess = SESSION;
    link_epoch = EPOCH;
    kmemcpy(link_peer_mac, peer, ETH_ALEN);
    link_h[1].state = LINK_H_SENT;
    link_h[1].rid = REQUEST;
    link_h[1].epoch = EPOCH;
    rx_budget = 1;
    link_irq_rescue_tick();
    CHECK(!link_h[1].req_acked && net_rx_queued(NET_RX_LINK) == sizeof(ops) - 1);
    link_irq_rescue_tick();
    CHECK(link_h[1].req_acked && link_h[1].last_rx_tick == now);
    CHECK(link_last_fg_jiffy() == fg_time);
    for (unsigned i = 0; i < sizeof(ops); i++) {
        if (i == 1 || i == 2) continue;
        CHECK(net_rx_take(NET_RX_LINK, out, sizeof(out), &len) == 0);
        CHECK(out[ETH_HLEN + LINK_OFF_OP] == ops[i]);
    }
    CHECK(!net_rx_queued(NET_RX_LINK));
    link_h[0].rel_pending = 0;
    link_notify_session(1, 1, 0, 0, 0);
    u8 pl[LINK_NOTIFY_DATA_OFF] = {0};
    le_write32(pl + LINK_NOTIFY_HOST_GEN_OFF, 1);
    le_write16(pl + LINK_NOTIFY_SERVICE_OFF, 1);
    link_notify_rx(1, pl, sizeof(pl));
    slice.units = 0;
    u32 before = sent;
    CHECK(link_dispatch_fg(&slice) == IO_MORE && sent == before + 1);
    CHECK(link_dispatch_fg(&slice) == IO_MORE && sent == before + 1);
    slice.units = 0;
    CHECK(link_dispatch_fg(&slice) == IO_DONE && sent == before + 2);
    /* TX was selected with no RX pending. RX arrives before the retry. */
    link_init(local);
    slice.units = slice.max_units;
    CHECK(link_dispatch_fg(&slice) == IO_MORE);
    received = 0;
    CHECK(net_rx_demux_budget(&nic, local, 0, &budget) == sizeof(ops));
    before = sent;
    slice.units = 0;
    CHECK(link_dispatch_fg(&slice) == IO_MORE && sent == before + 1);
    CHECK(net_rx_queued(NET_RX_LINK) == sizeof(ops));
    return 0;
}
