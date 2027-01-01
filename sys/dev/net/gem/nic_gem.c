/* Borrow the service's DMA/device. P1g must exclude PLN1 RX and arrange
 * reset/PHY progress in lan_service; IRQ poll runs under link_platform_lock.
 * Shared FG holds the NIC guard (AC-NET-2). */
#include "nic_gem.h"
#include "sys/kern/io_work.h"
#include "sys/dev/net/gem/gem.h"
#include "os32/os32_kapi_shared.h"

/* Keep the existing credit limit while receiving directly from DMA. */
#define GEM_RX_SLOTS 23u
#define GEM_FRAME_BYTES 1514u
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
    struct gem *g = acquired ? gem_where->running(0) : 0;
    return g ? result(gem_rx_some(g, frame, cap, len, &fg_rx_left)) : OS32_ERR_HOSTDOWN;
}

static void mac(u8 *out) { (void)gem_where->running(out); }
static void poll(void)
{
    fg_rx_left = 0;
    struct gem *g = acquired ? gem_where->running(0) : 0;
    if (g && gem_poll(g, g->io.tb(g->io.ctx), 8u) >= 0)
        fg_rx_left = GEM_RX_SCAN_BUDGET;
}

static int fg_service(struct io_slice *slice)
{
    if (io_slice_take(slice)) poll();
    return IO_MORE;
}

static u32 credit(void)
{
    return acquired && gem_where->running(0) ? GEM_RX_SLOTS * GEM_FRAME_BYTES : 0;
}

static const struct NetNicOps ops = { tx, rx, mac, poll, credit, fg_service, 1 };
static int acquire(const struct NetNicOps **out)
{
    if (!out) return OS32_ERR_INVAL;
    if (!gem_where->running(0)) return OS32_ERR_NOSYS;
    if (acquired) return OS32_ERR_BUSY;
    acquired = 1; fg_rx_left = 0; *out = &ops;
    return 0;
}
static void release(void) { acquired = 0; fg_rx_left = 0; }
const struct NetAdapter net_gem_adapter = { acquire, release };
