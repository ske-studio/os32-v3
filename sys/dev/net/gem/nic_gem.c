/* Borrow the service's DMA/device. P1g must exclude PLN1 RX and arrange
 * reset/PHY progress in lan_service; IRQ poll runs under link_platform_lock.
 * Shared FG holds the NIC guard (AC-NET-2). */
#include "nic_gem.h"
#include "sys/kern/io_work.h"
#include "sys/kern/kstring.h"
#include "sys/dev/net/gem/gem.h"
#include "os32/os32_kapi_shared.h"

/* Advertise the free space in the adapter FIFO. */
#define GEM_RX_SLOTS 23u
#define GEM_FRAME_BYTES 1514u
/* Whole words per slot, so both copies of a frame move by words. */
#define GEM_SLOT_BYTES ((GEM_FRAME_BYTES + 3u) & ~3u)
static u8 packet[GEM_RX_SLOTS][GEM_SLOT_BYTES] __attribute__((aligned(4)));
static u32 packet_len[GEM_RX_SLOTS], packet_head, packet_count;
static int acquired;
static u32 fg_rx_left;

static const struct GemWhere *gem_where;

int nic_gem_attach(struct nic_slot *host, const void *where)
{
    (void)host;
    gem_where = where;
    return NIC_UP;
}

static int result(int rc)
{
    switch (rc) {
    case GEM_OK: return 0;
    case GEM_AGAIN: case GEM_EBUSY: return OS32_ERR_AGAIN;
    case GEM_EINVAL: return OS32_ERR_INVAL;
    case GEM_ERANGE: return OS32_ERR_NOSPC;
    case GEM_ENODEV: return OS32_ERR_HOSTDOWN;
    case GEM_ETIME: return OS32_ERR_TIMEOUT;
    default: return OS32_ERR_IO;
    }
}

static int tx(const void *frame, u32 len)
{
    struct gem *g = acquired ? gem_where->running(0) : 0;
    return g ? result(gem_tx(g, frame, len)) : OS32_ERR_HOSTDOWN;
}

static int rx(void *frame, u32 cap, u32 *len)
{
    if (!frame || !len) return OS32_ERR_INVAL;
    if (!acquired || !gem_where->running(0)) return OS32_ERR_HOSTDOWN;
    if (!packet_count) return OS32_ERR_AGAIN;
    *len = packet_len[packet_head];
    if (cap < *len) return OS32_ERR_NOSPC;
    kmemcpy(frame, packet[packet_head], *len);
    packet_head = (packet_head + 1) % GEM_RX_SLOTS;
    packet_count--;
    return 0;
}

static void mac(u8 *out) { (void)gem_where->running(out); }
static void poll(void)
{
    fg_rx_left = 0;
    struct gem *g = acquired ? gem_where->running(0) : 0;
    if (!g || gem_poll(g, g->io.tb(g->io.ctx), 8u) < 0 ||
        !gem_where->running(0)) {
        packet_head = packet_count = 0;
        return;
    }
    /* All receive calls share eight descriptor inspections, including bad
     * frames and OWN, while filling the available packet slots. */
    u32 budget = GEM_RX_SCAN_BUDGET;
    while (packet_count < GEM_RX_SLOTS && budget) {
        u32 tail = (packet_head + packet_count) % GEM_RX_SLOTS, n = 0;
        if (gem_rx_some(g, packet[tail], GEM_FRAME_BYTES, &n, &budget) != GEM_OK) break;
        packet_len[tail] = n;
        packet_count++;
    }
}
/* One status/TX batch, followed by at most eight individual RX units. */
static int fg_service(struct io_slice *slice)
{
    struct gem *g = acquired ? gem_where->running(0) : 0;
    if (g && !fg_rx_left) {
        if (!io_slice_take(slice)) return IO_MORE;
        if (gem_poll(g, g->io.tb(g->io.ctx), 8u) < 0 ||
            !gem_where->running(0)) g = 0;
        else fg_rx_left = GEM_RX_SCAN_BUDGET;
    }
    while (g && fg_rx_left && packet_count < GEM_RX_SLOTS) {
        if (!io_slice_take(slice)) return IO_MORE;
        u32 tail = (packet_head + packet_count) % GEM_RX_SLOTS;
        u32 head = g->rx_head;
        u32 budget = 1;
        int rc = gem_rx_some(g, packet[tail], GEM_FRAME_BYTES, &packet_len[tail], &budget);
        fg_rx_left--;
        if (rc == GEM_OK) packet_count++;
        else if (rc != GEM_AGAIN || head == g->rx_head) break;
    }
    fg_rx_left = 0;
    if (!g) packet_head = packet_count = 0;
    return IO_MORE;
}
static u32 fifo_free_slots(void)
{
    return acquired && gem_where->running(0) ?
        GEM_RX_SLOTS - packet_count : 0;
}
static u32 credit(void) { return fifo_free_slots() * GEM_FRAME_BYTES; }

static const struct NetNicOps ops = { tx, rx, mac, poll, credit, fg_service, 1 };
static int acquire(const struct NetNicOps **out)
{
    if (!out) return OS32_ERR_INVAL;
    if (!gem_where->running(0)) return OS32_ERR_NOSYS;
    if (acquired) return OS32_ERR_BUSY;
    acquired = 1; fg_rx_left = 0; packet_head = packet_count = 0; *out = &ops;
    return 0;
}
static void release(void) { acquired = 0; fg_rx_left = 0; packet_head = packet_count = 0; }
const struct NetAdapter net_gem_adapter = { acquire, release };
