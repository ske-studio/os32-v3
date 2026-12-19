#include "kdebug_measure.h"
/* Shared bounded receive owner; NET_HOSTSVC_DESIGN §2 and addendum #2. */
#include "nic_rx.h"
#include "rx_work.h"
#include "sys/kern/irq/tick_budget.h"
#include "link.h"
#include "io.h"
#include "kstring.h"
#include "os32_kapi_shared.h"

#define SFS_SLOTS 4u
#define LINK_SLOTS 23u
#define RX_FRAME_BYTES (ETH_FRAME_MAX - ETH_FCS_LEN)
struct RxQueue {
    u8 (*frames)[RX_FRAME_BYTES];
    u32 *lengths;
    u32 capacity, head, count;
};
static u8 sfs_frames[SFS_SLOTS][RX_FRAME_BYTES], link_frames[LINK_SLOTS][RX_FRAME_BYTES];
static u32 sfs_lengths[SFS_SLOTS], link_lengths[LINK_SLOTS];
static struct RxQueue sfs_queue = { .frames = sfs_frames, .lengths = sfs_lengths,
                                    .capacity = SFS_SLOTS };
static struct RxQueue link_queue = { .frames = link_frames, .lengths = link_lengths,
                                     .capacity = LINK_SLOTS };
static u8 link_order[LINK_SLOTS] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22
};
static u8 rx_frame[RX_FRAME_BYTES];
/* Overflow counters remain cumulative across protocol queue resets. */
u32 net_rx_sfs_dropped, net_rx_link_dropped;

static struct RxQueue *rx_queue(u16 protocol)
{
    if (protocol == NET_RX_SFS) return &sfs_queue;
    if (protocol == NET_RX_LINK) return &link_queue;
    return 0;
}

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
        /* Keep frames in the NIC while the link queue is full: link_tick drains
         * it every tick, so ACK/RESP bursts wait instead of being dropped. The
         * SFS queue may stay full with no reader, so it still drops newest. */
        if (link_queue.count == LINK_SLOTS) { net_rx_schedule(); break; }
        /* Include clock costs, preserving the guarantee if rescue cannot run. */
        if (!rx_work_take(b)) { net_rx_schedule(); break; }
        if (!(tick_budget_peek(tick_budget_cnt(IRQ0_SLOT_BUDGET_US / 2),
                               tick_budget_cnt(NET_TAIL_RX_US)) &&
              tick_budget_take(tick_budget_cnt(IRQ0_SLOT_BUDGET_US / 2),
                               tick_budget_cnt(NET_TAIL_RX_US)))) {
            net_rx_schedule(); break;
        }
        u32 len = 0;
        BULK_OBSERVE(unsigned long long start = bulk_stamp();)
        if (ops->rx(rx_frame, sizeof(rx_frame), &len)) break;
        BULK_OBSERVE(bulk_end(BP_NIC_COPY, start);)
        count++;
        if (len < ETH_HLEN || len > sizeof(rx_frame)) continue;
        if (rx_frame[ETH_TYPE_OFF] != (OS32_ETHERTYPE >> 8) ||
            rx_frame[ETH_TYPE_OFF + 1] != (OS32_ETHERTYPE & 255)) continue;
        if (peer && !mac_equal(rx_frame + ETH_ALEN, peer)) continue;
        int own = mac_equal(rx_frame, local);
        if (!own && !mac_equal(rx_frame, broadcast)) continue;
        const u8 *p = rx_frame + ETH_HLEN;
        u32 n = len - ETH_HLEN;
        int sfs = n >= 3 && p[0] == 0x05 && p[1] == 0x53 && p[2] == 0x46;
        if (!own && (sfs || n == 0 || p[0] != LINK_OP_HELLO)) continue;
        net_rx_note();
        struct RxQueue *q = sfs ? &sfs_queue : &link_queue;
        unsigned int flags = irq_save();
        if (q->count == q->capacity) {
            irq_restore(flags);
            if (sfs) net_rx_sfs_dropped++;
            else net_rx_link_dropped++;
            continue;
        }
        u32 tail = sfs ? (q->head + q->count) % SFS_SLOTS : link_order[q->count];
        irq_restore(flags);
        BULK_OBSERVE(unsigned long long copy_start = bulk_stamp();)
        kmemcpy(q->frames[tail], rx_frame, len);
        BULK_OBSERVE(bulk_end(BP_HANDOFF, copy_start);)
        flags = irq_save();
        q->lengths[tail] = len;
        q->count++;
        irq_restore(flags);
    }
    return count;
}

void net_rx_demux(const struct NetNicOps *ops, const u8 local[6], const u8 peer[6])
{
    struct rx_work_budget b;
    rx_work_begin(&b, net_perf().scan);
    net_rx_demux_budget(ops, local, peer, &b);
}

u32 net_rx_queued(u16 protocol)
{
    struct RxQueue *q = rx_queue(protocol);
    return q ? q->count : 0;
}

/* IF is clear. Keep free slots in order too, so an enqueue copying into
 * the first free slot can still publish it after an interrupt takes a frame. */
static int take_slot(struct RxQueue *q, u32 pos, void *out, u32 cap, u32 *len)
{
    u32 slot = q == &link_queue ? link_order[pos] : q->head;
    *len = q->lengths[slot];
    if (cap < *len) return OS32_ERR_NOSPC;
    BULK_OBSERVE(unsigned long long copy_start = bulk_stamp();)
    kmemcpy(out, q->frames[slot], *len);
    BULK_OBSERVE(if (q == &link_queue) bulk_end(BP_LINK_COPY, copy_start);)
    if (q == &link_queue) {
        for (u32 i = pos; i + 1 < LINK_SLOTS; i++)
            link_order[i] = link_order[i + 1];
        link_order[LINK_SLOTS - 1] = slot;
    } else {
        q->head = (q->head + 1) % SFS_SLOTS;
    }
    q->count--;
    return 0;
}

int net_rx_take(u16 protocol, void *out, u32 cap, u32 *len)
{
    struct RxQueue *q = rx_queue(protocol);
    if (!q || !out || !len) return OS32_ERR_INVAL;
    if (!q->count) net_nic_poll_once();
    unsigned int flags = irq_save();
    int rc = q->count ? take_slot(q, 0, out, cap, len) : OS32_ERR_AGAIN;
    irq_restore(flags);
    return rc;
}

int net_rx_take_match(u16 protocol, int (*match)(const u8 *frame, u32 len),
                      void *out, u32 cap, u32 *len)
{
    if (protocol != NET_RX_LINK || !match || !out || !len) return OS32_ERR_INVAL;
    unsigned int flags = irq_save();
    int rc = OS32_ERR_AGAIN;
    for (u32 i = 0; i < link_queue.count; i++) {
        u32 slot = link_order[i];
        if (match(link_frames[slot], link_lengths[slot])) {
            rc = take_slot(&link_queue, i, out, cap, len);
            break;
        }
    }
    irq_restore(flags);
    return rc;
}

void net_rx_reset(u16 protocol)
{
    unsigned int flags = irq_save();
    struct RxQueue *q = rx_queue(protocol);
    if (q && !net_rx_defer_reset(protocol)) {
        q->head = q->count = 0;
        if (q == &link_queue)
            for (u32 i = 0; i < LINK_SLOTS; i++) link_order[i] = i;
    }
    irq_restore(flags);
}
