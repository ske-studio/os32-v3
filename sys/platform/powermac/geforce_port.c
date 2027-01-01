#include "platform_gf.h"
#include "platform_ppc_memmap.h"
#include "dac_window.h"
#include "lan_boot.h"
#include "kboot_info.h"
#include "sys/arch/ppc/kernel_boot.h"
#include "sys/dev/pci/pci.h"
#include "sys/kern/mm/pgalloc.h"
#include "paging.h"
#include "pm_console.h"
#include "display_provider.h"
#include "geforce_contract.h"
#include "geforce_module.h"
#include "gf_production.h"
#include "production.h"
#include "kprintf.h"

/* 本体の文字端末とカードの GUI は別の端子。切替器は無い。 */
int gfp_route_to_card(void) { return 0; }
int gfp_route_to_host(void) { return 0; }
int gfp_route_check(void) { return 0; }
int gfp_route_select_host(void) { return 0; }
void gfp_console_safe(int on) { (void)on; }
int gfp_route_safe(void) { return 1; }

STATIC_ASSERT(PM_GF_BAR1_VA + GF_PRODUCTION_BAR1_BYTES == MEM_APP_BAND_BASE,
              geforce_window_end);
static const u32 win_va[] = {PM_GF_BAR0_VA, PM_GF_BAR1_VA, PM_GF_BAR2_VA};
static const u32 win_len[] = {GF_PRODUCTION_BAR0_BYTES, GF_PRODUCTION_BAR1_BYTES,
                              PM_GF_BAR0_VA - PM_GF_BAR2_VA};
static u32 win_pa[RECOVER_BAR_COUNT];
static const char *reason;
static int loaded;

static int win_find(const u32 *base, u32 a, u32 bytes, u32 *index)
{
    for (u32 i = 0; i < RECOVER_BAR_COUNT; i++) {
        if (base[i] && bytes <= win_len[i] && a - base[i] <= win_len[i] - bytes) {
            *index = i;
            return 0;
        }
    }
    return -1;
}

void *pm_gf_vram_va(u32 phys)
{
    u32 base = win_pa[GF_MODE_VRAM_BAR];
    if (!base || phys - base >= GF_PRODUCTION_BAR1_BYTES) return NULL;
    return (void *)(uptr)(PM_GF_BAR1_VA + (phys - base));
}

int gfp_map(u32 phys, u32 bytes, volatile u8 **va)
{
    u32 i;
    if (!va || !bytes || ((phys | bytes) & (PAGE_SIZE - 1)) ||
        win_find(win_pa, phys, bytes, &i)) return -1;
    u32 v = win_va[i] + (phys - win_pa[i]);
    if (paging_map_phys(v, phys, bytes / PAGE_SIZE, PAGE_RW | PTE_PCD)) return -1;
    *va = (volatile u8 *)(uptr)v;
    return 0;
}

int gfp_unmap(volatile u8 *va, u32 bytes)
{
    u32 i, v = (u32)(uptr)va;
    if (!bytes || ((v | bytes) & (PAGE_SIZE - 1)) ||
        win_find(win_va, v, bytes, &i)) return -1;
    return paging_set_not_present(v, v + bytes - 1);
}

static int pm_gf_find(void)
{
    const struct pm_pci_capture *c = &ppc_boot_info()->pci;
    for (unsigned i = 0; i < c->functions; i++)
        if (c->function[i].vendor == PCI_VENDOR_NVIDIA &&
            c->function[i].device == PCI_DEVICE_NV44A) return i;
    return -1;
}

int gf_production_identify(struct gf_production_resources *out)
{
    const struct pm_pci_capture *c = &ppc_boot_info()->pci;
    const u32 lengths[] = {GF_PRODUCTION_BAR0_BYTES, GF_PRODUCTION_BAR1_BYTES,
                           GF_PRODUCTION_BAR2_BYTES};
    struct gf_production_resources next = {0};
    u32 bdf = 0;
    int n = pm_gf_find();
    if (!out) return -1;
    *out = next;
    reason = "id";
    if (n < 0) return -1;
    reason = "bar";
    for (u32 i = 0; i < RECOVER_BAR_COUNT; i++) {
        struct recover_bar_extent *bar = &next.bars[i];
        const struct pm_of_assignment *a = pm_pci_window(c, n,
            PCI_CFG_BAR0 + i * PCI_CFG_BAR_STRIDE, 2, &bar->base, &bar->length);
        if (!a || bar->length != lengths[i] || !bar->base || a->base != bar->base)
            return -1;
        if (!i) bdf = a->hi & 0x00ffff00;
    }
    reason = "host";
    int bridge = c->function[n].bridge;
    const struct pm_of_bridge *host = &c->bridge[c->bridge[bridge].host];
    struct pm_pci pci = {host->first, host->last, bdf, pm_bridge_lookup(host->id)};
    if (pm_pci_alt(&pci)) return -1;
    u32 bus = PM_PCI_ALT_BUS + (bdf >> 16), dev = (bdf >> 11) & 31;
    reason = "id";
    if ((bdf >> 8) & 7) return -1;
    next.identity = (struct recover_identity){
        .bdf = (bus << 8) | (dev << 3),
        .device = pci_cfg_read32(bus, dev, 0, PCI_CFG_VENDOR_ID),
        .subsys = pci_cfg_read32(bus, dev, 0, PCI_CFG_SUBSYS_VENDOR),
        .revision = pci_cfg_read32(bus, dev, 0, PCI_CFG_REVISION_ID) & PCI_REVISION_MASK
    };
    if (next.identity.device != RECOVER_GF_DEVICE ||
        next.identity.subsys != GF_PRODUCTION_SUBSYS) return -1;
    reason = "decode";
    if (!(pci_cfg_read32(bus, dev, 0, PCI_CFG_COMMAND) & PCI_CMD_MEM_ENABLE)) return -1;
    reason = "bar";
    for (u32 i = 0; i < RECOVER_BAR_COUNT; i++) {
        u32 raw = pci_cfg_read32(bus, dev, 0, PCI_CFG_BAR0 + i * PCI_CFG_BAR_STRIDE);
        u32 base = next.bars[i].base, first = base / PAGE_SIZE;
        u32 attr = i == GF_MODE_VRAM_BAR ? PCI_BAR_MEM_PREFETCH : PCI_BAR_MEM_TYPE32;
        if (raw != (base | attr) ||
            pgalloc_range_has_ram(first, first + lengths[i] / PAGE_SIZE)) return -1;
        next.bars[i] = (struct recover_bar_extent){raw, base, lengths[i], 1};
    }
    next.identity.bar0 = next.bars[0].raw;
    *out = next;
    for (u32 i = 0; i < RECOVER_BAR_COUNT; i++) win_pa[i] = next.bars[i].base;
    reason = "ledger";
    return 0;
}

static int attach(void)
{
    if (pm_gf_find() < 0) {
        kprintf(KLOG_ATTR, "[geforce] no card\n");
        return -1;
    }
    u32 high = ppc_boot_info()->high_end;
    if (!high || high > PM_GF_BAR2_VA) {
        kprintf(KLOG_ATTR, "[geforce] ram layout not supported\n");
        return -1;
    }
    if (geforce_collect()) {
        kprintf(KLOG_ATTR, "[geforce] not attached reason=%s\n", reason);
        return -1;
    }
    /* Keep the setting when the card is refused; no MMIO access before this. */
    if (pm_gfx_oneshot("geforce")) return -1;
    gf_production_select();
    if (geforce_map()) return -1;
    return geforce_module_load();
}

int pm_geforce_load(void)
{
    loaded = !attach();
    if (loaded) return 0;
    gfx_set_backend_pref(LEDGER_SF_OF_FB);
    return -1;
}

int pm_geforce_loaded(void) { return loaded; }
