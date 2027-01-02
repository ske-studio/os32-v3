/* RAGE128_DRV_DESIGN §8.6, FreeBSD r128_cce.c (PCI GART). */
#include "r128_send.h"
#include "r128_disp.h"
#include "endian_le.h"
#include "kprintf.h"
#include "kstring.h"
#include "reboot.h"

enum { RING_WORDS = 16384, MASK = RING_WORDS - 1, MIRROR = 32, FIRST = 17, ENTRIES = 8192 };
static u32 tail, notified, space;
static struct reboot_hook hook;

static int r128_reboot(void *opaque)
{
    (void)opaque;
    r128_irq_stop();
    return r128_send_stop();
}

int r128_ring_start(void)
{
    if (!r128->ring || !r128->gart || !r128->dma_sync || !r128->bus_master ||
        r128_mmio_idle(50000) || r128->bus_master(1)) return OS32_ERR_NOSYS;
    reg_update(0x0a18, 0, 0x00e00000);
    reg_write(0x017c, 0);
    /* Keep application mappings across mode switches. */
    for (u32 i = 0; i < FIRST; i++)
        le32_wr(r128->gart + i, r128->ring_phys + i * 4096);
    r128->dma_sync(r128->gart, FIRST * 4, 1);
    reg_write(0x017c, r128->gart_phys);
    reg_write(0x0700, 0x02000000);
    reg_write(0x0714, 0);
    reg_write(0x0710, 0);
    tail = notified = 0;
    space = RING_WORDS;
    reg_write(0x0708, 0x02020204);
    (void)mmio_rd32_le(r128->mmio + 0x07f0);
    reg_update(0x0030, 0x40, 0);
    r128_cce_microcode();
    r128_engine_pulse();
    reg_write(0x15e4, 0);
    /* 64BM_64VCBM_64INDBM: X.Org r128_dri.h R128_DEFAULT_CCE_BM_MODE. */
    reg_write(0x0704, 0x8800000d);
    (void)mmio_rd32_le(r128->mmio + 0x07f0);
    reg_write(0x07fc, 0x40000000);

    u32 words[2], *p = words;
    r128_put(&p, 0x15e4, 0x52313238);
    if (!r128_ring_send(words, 2)) {
        r128_ring_kick();
        u32 start = r128->now_us();
        do {
            if (mmio_rd32_le(r128->mmio + 0x15e4) == words[1]) {
                if (!hook.run) {
                    hook.run = r128_reboot;
                    sys_register_reboot(&hook);
                }
                kprintf(KLOG_ATTR, "[rage128] ring ok\n");
                return 0;
            }
        } while (!r128_expired(start, R128_WAIT_US));
    }
    r128_ring_halt();
    kprintf(KLOG_ATTR, "[rage128] ring none\n");
    return OS32_ERR_NOSYS;
}

void r128_ring_kick(void)
{
    if (notified == tail) return;
    reg_write(0x0714, tail);
    (void)mmio_rd32_le(r128->mmio + 0x0714);
    notified = tail;
}

/* A full ring can hold seconds of work. Only a head that stops is a timeout. */
static bool stalled(u32 head, u32 *last, u32 *start, u32 limit)
{
    if (!r128_expired(*start, limit)) return false;
    if (head == *last) return true;
    *last = head;
    *start = r128->now_us();
    return false;
}

static u32 refresh_space(void)
{
    u32 head = mmio_rd32_le(r128->mmio + 0x0710);
    space = (head - tail) & MASK;
    if (!space) space = RING_WORDS;
    return head;
}

static int reserve(u32 n)
{
    if (space > n) return 0;
    r128_ring_kick();
    u32 last = refresh_space();
    if (space > n) return 0;
    u32 start = r128->now_us();
    while (!stalled(refresh_space(), &last, &start, R128_WAIT_US))
        if (space > n) return 0;
    return OS32_ERR_TIMEOUT;
}

static inline u32 ring_word(u32 value)
{
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return __builtin_bswap32(value);
#else
    return value;
#endif
}

static void put_words(const u32 *words, u32 n)
{
    u32 *ring = r128->ring;
    u32 first = n < RING_WORDS - tail ? n : RING_WORDS - tail;
    for (u32 i = 0; i < first; i++) ring[tail + i] = ring_word(words[i]);
    for (u32 i = first; i < n; i++) ring[i - first] = ring_word(words[i]);
}

static void commit(u32 n)
{
    u32 *ring = r128->ring;
    u32 first = n < RING_WORDS - tail ? n : RING_WORDS - tail;
    if (tail < MIRROR || n > first) {
        u32 pos = tail < MIRROR ? tail : 0;
        u32 len = tail < MIRROR ? first : n - first;
        if (len > MIRROR - pos) len = MIRROR - pos;
        kmemcpy(ring + RING_WORDS + pos, ring + pos, len * 4);
        r128->dma_sync(ring + RING_WORDS, MIRROR * 4, 1);
    }
    r128->dma_sync(ring + tail, first * 4, 1);
    if (n > first) r128->dma_sync(ring, (n - first) * 4, 1);
    tail = (tail + n) & MASK;
    space -= n;
}

int r128_ring_send(const u32 *words, u32 n)
{
    int rc = reserve(n);
    if (rc) return rc;
    put_words(words, n);
    commit(n);
    return 0;
}

int r128_ring_color(const u32 *header, u32 n, const u8 *src, u32 pitch, u32 stride, u32 rows)
{
    u32 total = n + (stride * rows + 3) / 4;
    int rc = reserve(total);
    if (rc) return rc;
    put_words(header, n);
    u8 *ring = (u8 *)r128->ring;
    u32 pos = ((tail + n) & MASK) * 4;
    if ((stride * rows) & 3) r128->ring[(tail + total - 1) & MASK] = 0;
    for (u32 i = 0; i < rows; i++) {
        u32 left = RING_WORDS * 4 - pos;
        const u8 *row = src + i * pitch;
        if (stride > left) {
            kmemcpy(ring + pos, row, left);
            kmemcpy(ring, row + left, stride - left);
        } else kmemcpy(ring + pos, row, stride);
        pos = (pos + stride) & (RING_WORDS * 4 - 1);
    }
    commit(total);
    return 0;
}

int r128_ring_halt(void)
{
    r128_cce_halt();
    reg_write(0x0714, 0);
    reg_write(0x0710, 0);
    tail = notified = 0;
    space = RING_WORDS;
    reg_update(0x0030, 0, 0x40);
    return r128->bus_master(0) ? OS32_ERR_IO : 0;
}

int r128_ring_idle(u32 dl_us)
{
    reg_write(0x0714, tail | 0x80000000);
    notified = tail;
    u32 start = r128->now_us(), last = tail, head;
    while ((head = mmio_rd32_le(r128->mmio + 0x0710)) != tail) {
        if (!dl_us) return OS32_ERR_BUSY;
        if (stalled(head, &last, &start, dl_us)) return OS32_ERR_TIMEOUT;
    }
    return r128_cce_idle(dl_us);
}

int r128_gart_bind(void *ctx, const u32 *pfn, u32 n, u32 *gpu_off)
{
    (void)ctx;
    if (r128_send_kind() != 3) return OS32_ERR_NOSYS;
    int rc = r128_idle(R128_WAIT_US);
    if (rc) return rc;
    u32 run = 0;
    for (u32 i = FIRST; i < ENTRIES; i++) {
        run = r128->gart[i] ? 0 : run + 1;
        if (run != n) continue;
        u32 index = i + 1 - n;
        for (u32 j = 0; j < n; j++) le32_wr(r128->gart + index + j, pfn[j] << 12);
        r128->dma_sync(r128->gart + index, n * 4, 1);
        *gpu_off = index << 12;
        return 0;
    }
    return OS32_ERR_NOSPC;
}

int r128_gart_unbind(void *ctx, u32 gpu_off, u32 n)
{
    (void)ctx;
    int rc = r128_idle(R128_WAIT_US);
    if (rc) return rc;
    u32 *entries = r128->gart + (gpu_off >> 12);
    for (u32 j = 0; j < n; j++) entries[j] = 0;
    r128->dma_sync(entries, n * 4, 1);
    return 0;
}

const struct r128_sender r128_ring = {
    .start = r128_ring_start,
    .send = r128_ring_send,
    .kick = r128_ring_kick,
    .idle = r128_ring_idle,
    .halt = r128_ring_halt,
    .hostdata = r128_cce_hostdata,
};
