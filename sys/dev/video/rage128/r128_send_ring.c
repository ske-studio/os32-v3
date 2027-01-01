/* RAGE128_DRV_DESIGN §8.6, FreeBSD r128_cce.c (PCI GART). */
#include "r128_send.h"
#include "r128_disp.h"
#include "endian_le.h"
#include "kprintf.h"
#include "reboot.h"

enum { RING_WORDS = 16384, MASK = RING_WORDS - 1, MIRROR = 32, FIRST = 17, ENTRIES = 8192 };
static u32 tail;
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
    tail = 0;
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

int r128_ring_send(const u32 *words, u32 n)
{
    u32 start = r128->now_us();
    for (;;) {
        u32 space = (mmio_rd32_le(r128->mmio + 0x0710) - tail) & MASK;
        if ((space ? space : RING_WORDS) > n) break;
        if (r128_expired(start, R128_WAIT_US)) return OS32_ERR_TIMEOUT;
    }
    u32 *ring = r128->ring;
    for (u32 i = 0; i < n; i++) {
        u32 pos = (tail + i) & MASK;
        le32_wr(ring + pos, words[i]);
        if (pos < MIRROR) le32_wr(ring + RING_WORDS + pos, words[i]);
    }
    u32 first = n < RING_WORDS - tail ? n : RING_WORDS - tail;
    r128->dma_sync(ring + tail, first * 4, 1);
    if (n > first) r128->dma_sync(ring, (n - first) * 4, 1);
    if (tail < MIRROR || n > first) r128->dma_sync(ring + RING_WORDS, MIRROR * 4, 1);
    tail = (tail + n) & MASK;
    reg_write(0x0714, tail);
    (void)mmio_rd32_le(r128->mmio + 0x0714);
    return 0;
}

int r128_ring_halt(void)
{
    r128_cce_halt();
    reg_write(0x0714, 0);
    reg_write(0x0710, 0);
    tail = 0;
    reg_update(0x0030, 0, 0x40);
    return r128->bus_master(0) ? OS32_ERR_IO : 0;
}

int r128_ring_idle(u32 dl_us)
{
    u32 start = r128->now_us();
    reg_write(0x0714, tail | 0x80000000);
    while (mmio_rd32_le(r128->mmio + 0x0710) != tail) {
        if (!dl_us) return OS32_ERR_BUSY;
        if (r128_expired(start, dl_us)) return OS32_ERR_TIMEOUT;
    }
    if (!dl_us) return r128_cce_idle(0);
    u32 elapsed = r128->now_us() - start;
    return elapsed >= dl_us ? OS32_ERR_TIMEOUT : r128_cce_idle(dl_us - elapsed);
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
    .idle = r128_ring_idle,
    .halt = r128_ring_halt,
    .hostdata = r128_cce_hostdata,
};
