#include "sys/hal/gfx/gfx_internal.h"
/* RAGE128_DRV_DESIGN §§3–5, 8.1. */
#include "dac_window.h"
#include "endian_dma.h"
#include "kboot_info.h"
#include "lan_boot.h"
#include "platform_ppc_memmap.h"
#include "rh_observe.h"
#include "sys/arch/ppc/kernel_boot.h"
#include "sys/dev/video/rage128/rage128_module.h"
#include "sys/dev/video/rage128/r128_reg.h"
#include "sys/kern/idle_work.h"
#include "sys/kern/mm/paging.h"
#include "sys/kern/init/sysconfig.h"
#include "config.h"
#include "sys/fs/vfs.h"
#include "clock_source.h"
#include "kstring.h"
#include "kprintf.h"

#include "arch_cpu.h"
#include "mpic.h"
#include "pci_capture.h"
#include "pgalloc.h"
#include "memmap.h"

#define RAGE_FB_BYTES (64u << 20)
#define RAGE_FB_BAR 0x10
#define RAGE_REG_BAR 0x18

static u32 now_us(void)
{
    u32 lo, hi;
    platform_clock_read_us(&lo, &hi); /* checked before console startup */
    return lo;
}

static void udelay(u32 us)
{
    u32 start = now_us();
    while (now_us() - start < us) {}
}

static u32 window;
u32 pm_rage128_window(void) { return window; }

static struct pm_pci pci;

static int bus_master(int on)
{
    u32 cmd, bdf = pci.target_bdf;
    if (pm_pci_access(&pci, bdf, 4, 2, 0, &cmd)) return OS32_ERR_IO;
    cmd = on ? cmd | 4 : cmd & ~4u;
    if (pm_pci_access(&pci, bdf, 4, 2, 1, &cmd) ||
        pm_pci_access(&pci, bdf, 4, 2, 0, &cmd) || !!(cmd & 4) != on)
        return OS32_ERR_IO;
    return 0;
}

int pm_rage128_load(void)
{
    const struct pm_pci_capture *c = &ppc_boot_info()->pci;
    int i;
    for (i = 0; (unsigned)i < c->functions; i++)
        if (c->function[i].vendor == PM_RAGE_VENDOR &&
            c->function[i].device == PM_RAGE_DEVICE) break;
    if ((unsigned)i == c->functions) {
        kprintf(KLOG_ATTR, "[rage128] no card\n");
        return -1;
    }
    const struct pm_of_function *f = &c->function[i];
    kprintf(KLOG_ATTR, "[rage128] output_match=%d\n", f->id == pm_rh_output_node());
    static struct rage128_context ctx = {.now_us = now_us, .udelay = udelay};
    u32 bytes = 0, fb_bytes = 0;
    const struct pm_of_assignment *a = pm_pci_window(c, i, RAGE_REG_BAR, &ctx.bar2, &bytes);
    if (!a || bytes < PM_RAGE_REG_PAGES * PAGE_SIZE ||
        !pm_pci_window(c, i, RAGE_FB_BAR, &ctx.bar0, &fb_bytes) || fb_bytes != RAGE_FB_BYTES) {
        kprintf(KLOG_ATTR, "[rage128] invalid BAR incomplete=%u bridge=%d\n", c->incomplete, f->bridge);
        kprintf(KLOG_ATTR, "[rage128] bar2=%08x+%x bar0=%08x+%x\n", ctx.bar2, bytes, ctx.bar0, fb_bytes);
        return -1;
    }

    char value[SYS_CFG_ARG_BYTES];
    if (bootcfg_update("GFX", "of_fb", 0) || vfs_sync() ||
        bootcfg_get("GFX", value, sizeof(value)) != 1 || kstrcmp(value, "of_fb")) {
        kprintf(KLOG_ATTR, "[rage128] one-shot write failed, not loading\n");
        return -1;
    }

    u32 bdf = a->hi & 0x00ffff00, id = 0;
    const struct pm_of_bridge *host = &c->bridge[c->bridge[f->bridge].host];
    pci = (struct pm_pci){host->first, host->last, bdf, pm_bridge_lookup(host->id)};
    if (pm_pci_access(&pci, bdf, 0, 4, 0, &id) || id != 0x50461002 ||
        pm_pci_access(&pci, bdf, 4, 2, 0, &ctx.pci_command) || !(ctx.pci_command & 2)) {
        kprintf(KLOG_ATTR, "[rage128] PCI unavailable host=%d id=%08x command=%04x\n",
                pci.bridge != 0, id, ctx.pci_command);
        return -1;
    }
    if (paging_map_phys(PM_RAGE_REG_VA, ctx.bar2, PM_RAGE_REG_PAGES, PAGE_RW | PTE_PCD)) {
        kprintf(KLOG_ATTR, "[rage128] map failed\n");
        return -1;
    }
    ctx.mmio = (volatile u8 *)PM_RAGE_REG_VA;
    u32 vram = mmio_rd32_le(ctx.mmio + CONFIG_MEMSIZE);
    if (vram < R128_WINDOW_BYTES || vram > RAGE_FB_BYTES || vram % PAGE_SIZE) {
        kprintf(KLOG_ATTR, "[rage128] vram=%x\n", vram);
        return -1;
    }
    if (paging_map_phys(PM_RAGE_WINDOW_VA, ctx.bar0, R128_WINDOW_BYTES / PAGE_SIZE, PAGE_RW | PTE_PCD) ||
        paging_map_phys(PM_RAGE_CURSOR_VA, ctx.bar0 + vram - PAGE_SIZE, 1, PAGE_RW | PTE_PCD)) {
        kprintf(KLOG_ATTR, "[rage128] map failed\n");
        return -1;
    }
    ctx.vram = (volatile u8 *)PM_RAGE_WINDOW_VA;
    ctx.cursor = (volatile u8 *)PM_RAGE_CURSOR_VA;
    ctx.window_bytes = R128_WINDOW_BYTES;
    ctx.scan_view = &pm_scan_view;
    ctx.backend = &gfx_backend_rage128;
    ctx.height = &gfx_current_height;
    ctx.ref_khz = c->rage_ref_khz ? c->rage_ref_khz : 29500;
    ctx.edid_bytes = c->rage_edid_bytes;
    kmemcpy(ctx.edid, c->rage_edid, ctx.edid_bytes);
    const struct pm_rh_fb *fb = pm_rh_full_framebuffer();
    if (fb && ppc_boot_devices()->fb_va) {
        ctx.output_match = f->id == pm_rh_output_node() && fb->depth == 8;
        ctx.of_width = fb->width;
        ctx.of_height = fb->height;
        ctx.of_stride = fb->stride;
        ctx.clut = pm_rh_full_colors()->clut;
    }
    ctx.dma_sync = arch_dma_flush;
    ctx.bus_master = bus_master;
    u32 pfn;
    if (pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, 25, 0, 0x1000, LEDGER_BOTTOM_UP, &pfn)) {
        ctx.ring_phys = pfn * PAGE_SIZE;
        ctx.gart_phys = (pfn + 17) * PAGE_SIZE;
        ctx.ring = P2V(ctx.ring_phys);
        ctx.gart = P2V(ctx.gart_phys);
        kmemset(ctx.ring, 0, 25 * PAGE_SIZE);
        ctx.dma_sync(ctx.ring, 25 * PAGE_SIZE, 1);
    } else {
        kprintf(KLOG_ATTR, "[rage128] ring pages none\n");
    }
    ctx.irq = pm_irq_pci(host->id, bdf >> 16, (bdf >> 11) & 31, (bdf >> 8) & 7);
    if (ctx.irq != 0xff && pm_mpic_line_add(ctx.irq) < 0) ctx.irq = 0xff;
    int step = sysconfig_get_int(SYS_SYSTEM_CFG, "RAGE128_STEP", 4);
    ctx.step = step < 1 || step > 4 ? 4 : step;
    kprintf(KLOG_ATTR, "[rage128] step=%u\n", ctx.step);
    int rc = rage128_module_load(&ctx);
    kprintf(KLOG_ATTR, "[rage128] diag end rc=%d\n", rc);
    if (!rc) {
        window = ctx.bar0;
        /* Send the values to the host before the takeover can stop the CPU. */
        for (u32 start = now_us(); now_us() - start < 300000; ) idle_work_run();
    }
    return rc;
}
