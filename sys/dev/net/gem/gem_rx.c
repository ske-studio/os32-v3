#include "gem.h"

/* OpenBSD gemvar.h:260-271: descriptors are little-endian. */
static unsigned long long get64(const u8 *p)
{
    unsigned long long v = 0;
    for (u32 i = 0; i < 8; i++) v |= (unsigned long long)p[i] << (i * 8);
    return v;
}
static void put64(u8 *p, unsigned long long v)
{
    for (u32 i = 0; i < 8; i++) p[i] = (u8)(v >> (i * 8));
}

/* FBOFF puts the frame at 2 mod 4 while callers pass word-aligned storage, so
 * one side is always misaligned; kmemcpy would fall back to bytes here. The
 * buffer is cached RAM (gmac_dma.c maps only the rings uncached). */
typedef u32 frame_word __attribute__((aligned(1), may_alias));

static void copy_frame(u8 *dst, const u8 *src, u32 bytes)
{
    for (; bytes >= sizeof(frame_word); bytes -= sizeof(frame_word)) {
        *(frame_word *)dst = *(const frame_word *)src;
        dst += sizeof(frame_word);
        src += sizeof(frame_word);
    }
    while (bytes--) *dst++ = *src++;
}

int gem_rx_some(struct gem *g, void *frame, u32 cap, u32 *bytes, u32 *budget)
{
    u8 *base, *desc, *buf, *target;
    u32 completion, slot, producer, length;
    unsigned long long flags;
    int result;
    if (!g || g->state != GEM_STATE_READY || g->ring_publish_step != 3)
        return GEM_EBUSY;
    if (!frame || !bytes || !budget) return GEM_EINVAL;
    base = g->dma.cpu;
    /* FreeBSD sys/dev/gem/if_gem.c:1513-1542 (gem_rint):
     * snapshot the next incomplete slot before reading descriptors. */
    completion = g->io.read32(g->io.ctx, GEM_RX_COMPLETION);
    /* gem_rint:974-989: inspect at most eight descriptors per poll. */
    while (*budget && g->rx_head != completion) {
        (*budget)--;
        slot = g->rx_head;
        desc = base + GEM_POOL_RX_RING + slot * GEM_DESC_SIZE;
        if (g->io.sync(desc, GEM_DESC_SIZE, DMA_POSTREAD)) return GEM_EIO;
        flags = get64(desc + GEM_DESC_FLAGS_OFFSET);
        if (flags & GEM_RD_OWN) return GEM_AGAIN;
        buf = base + GEM_POOL_RX_BUF + slot * GEM_BUF_SIZE;
        if (g->io.sync(buf, GEM_BUF_SIZE, DMA_POSTREAD)) return GEM_EIO;
        /* gem_rint:998-1022: CRC and length are descriptor fields; FBOFF is 2. */
        length = (u32)((flags & GEM_RD_BUFSIZE) >> GEM_RD_BUFSHIFT);
        result = GEM_AGAIN;
        if ((flags & GEM_RD_BAD_CRC) || length < 14 || length > 1514) {
            g->rx_drops++;
        } else if (cap < length) {
            g->rx_drops++;
            result = GEM_ERANGE;
        } else {
            copy_frame(frame, buf + 2, length);
            *bytes = length;
            g->rx_packets++;
            result = GEM_OK;
        }
        /* gem_fill_rx_ring/add_rxbuf:1040-1087: refill producer, not consumer;
         * unlike BSD's mbufs, each fixed pool slot owns its own buffer. */
        producer = (slot + GEM_RX_PUBLISHED) % GEM_RX_RING_COUNT;
        target = base + GEM_POOL_RX_BUF + producer * GEM_BUF_SIZE;
        if (g->io.sync(target, GEM_BUF_SIZE, DMA_PREREAD)) return GEM_EIO;
        desc = base + GEM_POOL_RX_RING + producer * GEM_DESC_SIZE;
        /* gemvar.h:260-271: buffer sync, address, OWN flags, descriptor sync. */
        put64(desc + GEM_DESC_ADDR_OFFSET, g->dma.bus + GEM_POOL_RX_BUF + producer * GEM_BUF_SIZE);
        put64(desc + GEM_DESC_FLAGS_OFFSET, (GEM_BUF_SIZE << GEM_RD_BUFSHIFT) | GEM_RD_OWN);
        if (g->io.sync(desc, GEM_DESC_SIZE, DMA_PREWRITE)) return GEM_EIO;
        g->rx_head = (slot + 1) % GEM_RX_RING_COUNT;
        /* FreeBSD if_gem.c:1581-1589: fetches and kicks in groups of four. */
        if (g->rx_head % 4 == 0) {
            if (g->io.sync(base + GEM_POOL_RX_RING, GEM_RX_RING_COUNT * GEM_DESC_SIZE, DMA_PREWRITE)) return GEM_EIO;
            g->io.write32(g->io.ctx, GEM_RX_KICK, (g->rx_head + GEM_RX_PUBLISHED) % GEM_RX_RING_COUNT);
        }
        if (result != GEM_AGAIN) return result;
    }
    return GEM_AGAIN;
}

int gem_rx(struct gem *g, void *frame, u32 cap, u32 *bytes)
{
    u32 b = GEM_RX_SCAN_BUDGET;
    return gem_rx_some(g, frame, cap, bytes, &b);
}
