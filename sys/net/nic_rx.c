/* Shared bounded receive owner; NET_HOSTSVC_DESIGN §2 and addendum #2. */
#include "nic_rx.h"
#include "rx_work.h"
#include "sys/kern/irq/tick_budget.h"
#include "link.h"
#include "io.h"
#include "os32_kapi_shared.h"

#define LINK_SLOTS 23u
#define RX_FRAME_BYTES (ETH_FRAME_MAX - ETH_FCS_LEN)
struct RxQueue {
    u8 (*frames)[RX_FRAME_BYTES];
    u32 *lengths;
    u32 slots, head;
    u32 count;
};
static u8 link_frames[LINK_SLOTS][RX_FRAME_BYTES];
static u32 link_lengths[LINK_SLOTS];
static struct RxQueue link_queue = { .frames = link_frames, .lengths = link_lengths,
                                     .slots = LINK_SLOTS };

static int mac_equal(const u8 *a, const u8 *b)
{
    for (u32 i = 0; i < ETH_ALEN; i++)
        if (a[i] != b[i]) return 0;
    return 1;
}

u32 net_rx_demux_budget(const struct NetNicOps *ops, const u8 local[6],
                        const u8 peer[6], struct rx_work_budget *b)
{
    static const u8 broadcast[ETH_ALEN] = {255, 255, 255, 255, 255, 255};
    u32 count = 0;
    for (;;) {
        /* Leave frames in the NIC when link is full. */
        if (link_queue.count == LINK_SLOTS) { net_rx_schedule(); break; }
        if (!rx_work_take(b)) { net_rx_schedule(); break; }
        if (!(tick_budget_peek(tick_budget_cnt(IRQ0_SLOT_BUDGET_US / 2),
                               tick_budget_cnt(NET_TAIL_RX_US)) &&
              tick_budget_take(tick_budget_cnt(IRQ0_SLOT_BUDGET_US / 2),
                               tick_budget_cnt(NET_TAIL_RX_US)))) {
            net_rx_schedule(); break;
        }
        struct RxQueue *q = &link_queue;
        u32 tail = (q->head + q->count) % q->slots;
        u8 *f = q->frames[tail];
        u32 len = 0;
        if (ops->rx(f, RX_FRAME_BYTES, &len)) break;
        count++;
        if (len < ETH_HLEN || len > RX_FRAME_BYTES) continue;
        if (f[ETH_TYPE_OFF] != (OS32_ETHERTYPE >> 8) ||
            f[ETH_TYPE_OFF + 1] != (OS32_ETHERTYPE & 255)) continue;
        if (peer && !mac_equal(f + ETH_ALEN, peer)) continue;
        int own = mac_equal(f, local);
        if (!own && !mac_equal(f, broadcast)) continue;
        const u8 *p = f + ETH_HLEN;
        u32 n = len - ETH_HLEN;
        if (!own && (n == 0 || p[0] != LINK_OP_HELLO)) continue;
        net_rx_note();
        unsigned int flags = irq_save();
        q->lengths[tail] = len;
        q->count++;
        irq_restore(flags);
    }
    return count;
}

void net_rx_demux(const struct NetNicOps *ops, const u8 local[6], const u8 peer[6])
{
    struct rx_work_budget b;
    rx_work_begin(&b, NET_RX_SCAN_MAX);
    net_rx_demux_budget(ops, local, peer, &b);
}

u32 net_rx_queued(u16 protocol)
{
    return protocol == NET_RX_LINK ? link_queue.count : 0;
}

const u8 *net_rx_link_head(u32 *len)
{
    struct RxQueue *q = &link_queue;
    if (!q->count) return 0;
    *len = q->lengths[q->head];
    return q->frames[q->head];
}

void net_rx_link_done(void)
{
    struct RxQueue *q = &link_queue;
    unsigned int flags = irq_save();
    u32 slot = q->head;
    q->head = (slot + 1) % q->slots;
    q->count--;
    irq_restore(flags);
}

void net_rx_reset(u16 protocol)
{
    unsigned int flags = irq_save();
    struct RxQueue *q = &link_queue;
    if (protocol == NET_RX_LINK && !net_rx_defer_reset(protocol)) {
        q->head = 0;
        q->count = 0;
    }
    irq_restore(flags);
}
