/* Boot-only reservation, before ledger freeze. No display/device writes. */
#include "geforce_module.h"
#include "gf_production.h"
#include "gfx_hal.h"
#include "kprintf.h"
#include "device_reservation.h"
#include "production.h"
#include "vram_layout.h"
#include "../../../kern/mm/pgalloc.h"
#include "../../../kern/mm/memory_boot.h"
#include "../../../kern/mm/paging.h"
#define GF_BOOT_INSTMEM_BAR 2U
#define GF_BOOT_INSTMEM_MAX_BYTES GF_INSTMEM_BYTES(GF_VS_MAX)
#define GF_BOOT_INSTMEM_PT_PAGES \
    ((GF_BOOT_INSTMEM_MAX_BYTES + MEM_DEVICE_APERTURE_PDE_SIZE - 1) / MEM_DEVICE_APERTURE_PDE_SIZE)
/* BAR1 is aligned to its 256MiB extent. DISPLAY, push (at most two PTs)
 * and all layer-3 views share these PTs; count their union only once. */
#define GF_BOOT_VRAM_PT_PAGES \
    (GF_PRODUCTION_BAR1_BYTES / MEM_DEVICE_APERTURE_PDE_SIZE)
STATIC_ASSERT(GF_PRODUCTION_PT_PAGES ==
              GF_PRODUCTION_BAR0_BYTES / MEM_DEVICE_APERTURE_PDE_SIZE +
              GF_BOOT_INSTMEM_PT_PAGES + GF_BOOT_VRAM_PT_PAGES,
              geforce_boot_pt_budget);
/* BAR1 DISPLAY may be effective WC through MTRR. Ledger cache/intervals,
 * permanent reservations and the existing 75 display PTEs remain unchanged. */
static struct gf_production_resources boot_resources;
static u32 boot_owner, boot_resource_ids[RECOVER_BAR_COUNT];
static bool boot_resources_valid;
static struct geforce_platform platform;
static int reserve_fail(const char *stage)
{
    kprintf(KLOG_ATTR, "[geforce] boot_reserve fail stage=%s\n", stage);
    return -1;
}
static int reserve(void)
{
    return boot_resources_valid;
}

int geforce_collect(void)
{
    if (gf_production_identify(&boot_resources)) return -1;
    kprintf(KLOG_ATTR, "[geforce] pci 0:%u.0\n", RECOVER_GF_DEV);
    if (recover_gf_second() != U32_MAX)
        kprintf(KLOG_ATTR, "[geforce] second 0:%u.0 ignored\n", recover_gf_second());
    struct ledger_resource records[RECOVER_BAR_COUNT];
    for (u32 i = 0; i < RECOVER_BAR_COUNT; ++i) {
        const struct recover_bar_extent *b = &boot_resources.bars[i];
        u32 first = b->base / PAGE_SIZE;
        u32 end = first + b->length / PAGE_SIZE;
        records[i] = (struct ledger_resource){
            .decode_first=first, .decode_end=end,
            .raw_bar=b->raw, .bus=LEDGER_BUS_PCI, .bdf=RECOVER_GF_BDF,
            .vendor=(u16)boot_resources.identity.device,
            .device=(u16)(boot_resources.identity.device >> 16),
            .revision=boot_resources.identity.revision,
            .bar=i, .width_basis=LEDGER_WB_DATASHEET
        };
    }
    return ledger_device_commit(DEVRES_GROUP_PCI(RECOVER_GF_BDF), records,
                                RECOVER_BAR_COUNT, &boot_owner, boot_resource_ids);
}

/* STUB(gf-words): gfp_map を使う */
int geforce_map(void)
{
    if (!boot_owner || !gf_production_selected()) return -1;
    for (u32 i = 0; i < RECOVER_BAR_COUNT; ++i) {
        const struct recover_bar_extent *b = &boot_resources.bars[i];
        u32 first = b->base / PAGE_SIZE;
        u32 pages = i == GF_MODE_REGISTER_BAR ? b->length / PAGE_SIZE :
                    i == GF_MODE_VRAM_BAR ? PAGE_ALIGN_UP(GF_MODE_VRAM_BYTES) / PAGE_SIZE : 0;
        if (pages && paging_map_phys(b->base, b->base, pages, PAGE_RW | PTE_PCD))
            return reserve_fail("bar-map");
        if (pages && !ledger_resource_set_map(boot_resource_ids[i], first, first + pages))
            return reserve_fail("bar-ledger-map");
    }
    /* Precreate shared PTs before any live AS. Keep access closed until B5 map. */
    const struct recover_bar_extent *instmem = &boot_resources.bars[GF_BOOT_INSTMEM_BAR];
    u32 bytes = instmem->length < GF_BOOT_INSTMEM_MAX_BYTES ?
                instmem->length : GF_BOOT_INSTMEM_MAX_BYTES;
    if (paging_map_phys(instmem->base, instmem->base, bytes / PAGE_SIZE, PAGE_RW | PTE_PCD))
        return reserve_fail("instmem-map");
    if (paging_set_not_present(instmem->base, instmem->base + bytes - 1))
        return reserve_fail("instmem-close");
    /* PFB is not initialized on a cold card. Prepare the whole BAR1 tail;
     * devinit and command start determine V, R and B later. */
    const struct recover_bar_extent *vram = &boot_resources.bars[GF_MODE_VRAM_BAR];
    u32 display_end = PAGE_ALIGN_UP(GF_MODE_VRAM_BYTES);
    u32 view_phys = vram->base + display_end;
    u32 view_bytes = vram->length - display_end;
    if (paging_map_phys(view_phys, view_phys, view_bytes / PAGE_SIZE, PAGE_RW | PTE_PCD))
        return reserve_fail("vram-map");
    if (paging_set_not_present(view_phys, view_phys + view_bytes - 1))
        return reserve_fail("vram-close");
    platform.bar0_phys = boot_resources.bars[GF_MODE_REGISTER_BAR].base;
    platform.display_phys = boot_resources.bars[GF_MODE_VRAM_BAR].base;
    platform.resources = &boot_resources;
    boot_resources_valid = true;
    return 0;
}
int geforce_diag_held(void)
{
    return boot_owner && devres_current() == boot_owner;
}

int geforce_diag_use(bool take)
{
    if (take) {
        if (!boot_resources_valid) return OS32_ERR_IO;
        if (devres_current()) return OS32_ERR_BUSY;
        return devres_acquire(boot_owner);
    }
    devres_release(boot_owner);
    return 0;
}

struct geforce_platform *geforce_platform_get(void)
{
    platform.diag_use = geforce_diag_use;
    platform.diag_held = geforce_diag_held;
    platform.reserve = reserve;
    platform.wc_start = geforce_wc_start;
    platform.wc_stop = geforce_wc_stop;
    platform.report = geforce_wc_report;
    return gf_production_selected() ? &platform : 0;
}

u32 geforce_display_key(void)
{
    return boot_owner;
}

int geforce_resource_lookup(u32 base, u32 bytes, u32 *owner, u32 *rid)
{
    if (!boot_resources_valid || !owner || !rid || !bytes) return -1;
    unsigned long long end = (unsigned long long)base + bytes;
    u32 match = RECOVER_BAR_COUNT;
    for (u32 i = 0; i < RECOVER_BAR_COUNT; ++i) {
        const struct recover_bar_extent *b = &boot_resources.bars[i];
        if (base < b->base || end > (unsigned long long)b->base + b->length) continue;
        if (match != RECOVER_BAR_COUNT) return -1;
        match = i;
    }
    if (match == RECOVER_BAR_COUNT) return -1;
    *owner = boot_owner;
    *rid = boot_resource_ids[match];
    return 0;
}

int geforce_range_reserved(u32 base, u32 length)
{
    u32 owner, rid;
    if (geforce_resource_lookup(base, length, &owner, &rid)) return -1;
    u32 first = base / PAGE_SIZE;
    u32 end = ((unsigned long long)base + length + PAGE_SIZE - 1) / PAGE_SIZE;
    while (first<end) {
        u32 next=first;
        for (u32 i=0;i<ledger_region_count;i++) {
            const struct ledger_region *r=&ledger_regions[i];
            if (r->type==LEDGER_R_DEVICE && r->owner==owner &&
                (r->flags & LEDGER_RF_PERMANENT) && (r->res_mask & (1U << rid)) &&
                r->cache==LEDGER_CACHE_UC && r->first<=first && r->end>next)
                next=r->end;
        }
        if (next==first) return -1;
        first=next;
    }
    return 0;
}
