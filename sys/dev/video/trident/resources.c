/* Core boot transaction, TRIDENT_S3_DESIGN §3 / BARLEN_DESIGN §2.
 * X.Org trident_driver-1.4.0.c:1564-1629 maps PCI framebuffer/MMIO;
 * :520,564 skip MMIO enable/disable for PCI PC-98. No display I/O here.
 * The Ra266 bounds are NOT measured VRAM capacity. No BAR sizing writes.
 */
#include "sys/dev/video/trident/trident_display.h"
#include "trident.h"
#include "device_reservation.h"
#include "sys/dev/pci/pci.h"
#include "sys/kern/mm/pgalloc.h"
#include "gfx_hal.h"
#include "kprintf.h"
#include "sys/kern/exec/lease.h"
#include "gfx_format.h"
#include "io.h"
#include "sys/kern/kstring.h"

#ifndef TRI_RAM_FALLBACK_DEFAULT
#define TRI_RAM_FALLBACK_DEFAULT 1
#endif

#define TRI_BAR_COUNT 2u
#define TRI_BDF ((TRI_PCI_BUS << 8) | (TRI_PCI_SLOT << 3) | TRI_PCI_FUNCTION)

static struct trident_resources resources;
static bool attempted;
static bool mapped[TRI_BAR_COUNT], surface_created[TRI_BAR_COUNT];
static u32 rids[TRI_BAR_COUNT], display_capacity;
static int boot_rc;
static bool capacity_final, sids_fixed;
static u32 fixed_sids[TRI_BAR_COUNT], live_sids[TRI_BAR_COUNT];
static u32 bases[TRI_BAR_COUNT];
static const u32 vas[TRI_BAR_COUNT] = {MEM_TRIDENT_LFB_VA, MEM_TRIDENT_REGS_VA};
#define TRI_RES_COUNT 3u
#define TRI_BAR2_UPPER 0x00800000u
static u32 widths[TRI_RES_COUNT];
static const u32 maps[TRI_BAR_COUNT] = {TRI_BAR0_DECODE_BYTES, TRI_REG_MAPPED_BYTES};

static bool boot_context(void)
{
    return paging_current_cr3() == paging_kernel_pd_phys() &&
           !paging_live_addrspaces() && !kctx_irq_depth && !kctx_exc_depth;
}

const struct trident_resources *trident_resources_get(void)
{
    return resources.ready ? &resources : 0;
}

u32 trident_display_key(void)
{
    return resources.ready ? resources.owner : 0;
}

int trident_cancel_surfaces(void)
{
    /* No lease may outlive backing or mapping. */
    u32 sids[TRI_BAR_COUNT] = {live_sids[0], live_sids[1]};
    unsigned int flags = irq_save();
    int revoked = 0;
    for (u32 i = 0; i < TRI_BAR_COUNT; ++i) {
        if (surface_created[i]) {
            gfx_surface_unready |= 1u << sids[i];
            revoked += lease_revoke_surface(sids[i]);
            if (ledger_surfaces[sids[i]].lease_count) revoked++;
        }
    }
    irq_restore(flags);
    if (revoked) return TRI_E_BUSY;
    for (u32 i = TRI_BAR_COUNT; i-- > 0;) {
        if (!surface_created[i]) continue;
        if (!ledger_surface_release(sids[i])) return TRI_E_SURFACE;
        surface_created[i] = false;
    }
    display_capacity = 0;
    capacity_final = false;
    sids_fixed = false;
    resources.generation = 0;
    resources.display = (struct tri_surface){0};
    resources.client_surface = (struct tri_surface){0};
    resources.client = 0;
    resources.client_bytes = 0;
    return 0;
}

int trident_resources_rollback(bool armed)
{
    if (armed) return TRI_E_BUSY;
    if (!boot_context()) return TRI_E_STATE;
    int rc = trident_cancel_surfaces();
    if (rc) return rc;
    resources.ready = false;
    for (u32 i = TRI_BAR_COUNT; i-- > 0;) {
        if (!mapped[i]) continue;
        if (paging_set_not_present(vas[i], vas[i] + maps[i] - 1)) return TRI_E_MAP;
        if (!ledger_resource_set_map(rids[i], 0, 0)) return TRI_E_RESOURCE;
        mapped[i] = false;
    }
    resources.regs = resources.lfb = 0;
    resources.mapped_bytes = resources.regs_bytes = 0;
    if (attempted) boot_rc = TRI_E_STATE;
    return 0; /* DEVICE owner, records and decode reservations survive */
}

/* D:3534-3546 uses FbBase directly without ShadowFB. F5 reserves the
 * fixed display capacity before every offscreen allocation (D:3637-3661).
 * Initial prepare is provisional; ScreenInit fixes capacity, then only regen.
 * The callback is core text: it must not call module-owned F3/F5 functions. */
static int configure(const struct tri_mode *mode, u32 display_bytes, bool final)
{
    if (!resources.ready || kctx_irq_depth || kctx_exc_depth) return TRI_E_STATE;
    if (!mode) return TRI_E_INVAL;
    u8 cpp, format, hal_format;
    if (mode->depth == 8 && mode->bpp == 8) {
        cpp = 1; format = TRI_FMT_INDEX8; hal_format = GFX_BB_PACKED8;
    } else if (mode->depth == 16 && mode->bpp == 16) {
        cpp = 2; format = TRI_FMT_RGB565; hal_format = GFX_FMT_RGB565;
    } else if (mode->depth == 24 && mode->bpp == 32) {
        cpp = 4; format = TRI_FMT_XRGB8888; hal_format = GFX_FMT_XRGB8888;
    } else return TRI_E_NOSYS;
    if (capacity_final && final && display_bytes != display_capacity) return TRI_E_STATE;
    if (capacity_final && !final) display_bytes = display_capacity;
    if (!display_bytes || display_bytes % PAGE_SIZE ||
        display_bytes > resources.mapped_bytes || display_bytes > resources.decode_bytes)
        return TRI_E_CAP_TOO_SMALL;
    u32 pitch = (u32)mode->display_width * cpp;
    if (!mode->hd || !mode->vd || mode->display_width < mode->hd ||
        pitch > (u16)~0u) return TRI_E_INVAL;
    if (mode->vd > display_bytes / pitch) return TRI_E_CAP_TOO_SMALL;
    struct ledger_surface sf = {
        .first = bases[0] / PAGE_SIZE, .npages = display_bytes / PAGE_SIZE,
        .width = mode->hd, .height = mode->vd, .pitch = pitch,
        .owner = resources.owner, .backing = LEDGER_SB_VRAM,
        .backend = LEDGER_SF_TRIDENT, .role = LEDGER_ROLE_DISPLAY,
        .format = hal_format, .planes = 1, .cache = LEDGER_CACHE_UC,
        .perm_max = LEDGER_PERM_RW
    };
    unsigned int flags = irq_save();
    u32 cr3 = paging_current_cr3();
    paging_load_cr3(paging_kernel_pd_phys());
    int rc = TRI_E_SURFACE;
    u32 sids[TRI_BAR_COUNT] = {live_sids[0], live_sids[1]};
    u32 bits = 0, unready = 0;
    if (display_capacity) {
        bits = (1u << sids[0]) | (1u << sids[1]);
        unready = gfx_surface_unready & bits;
        if (!final && resources.display.width == mode->hd &&
            resources.display.height == mode->vd && resources.display.pitch == pitch &&
            resources.display.format == format) { rc = TRI_OK; goto done; }
        for (u32 i = 0; i < TRI_BAR_COUNT; ++i) {
            const struct ledger_surface *old = &ledger_surfaces[sids[i]];
            if (!old->npages || old->closing || old->gen == LEDGER_SURFACE_GEN_MAX)
                goto done;
            if (!capacity_final && (!(unready & (1u << sids[i])) || old->lease_count)) {
                rc = TRI_E_BUSY; goto done;
            }
        }
        gfx_surface_unready |= bits;
        int revoked = 0;
        for (u32 i = 0; i < TRI_BAR_COUNT; ++i) {
            revoked += lease_revoke_surface(sids[i]);
            if (ledger_surfaces[sids[i]].lease_count) revoked++;
        }
        if (revoked) { rc = TRI_E_BUSY; goto done; }
    }
    bool recreate = display_capacity && display_bytes != display_capacity;
    u32 client_owner = recreate ? ledger_surfaces[sids[1]].owner :
                       (resources.ram_fallback ? LEDGER_OWNER_BOOT : resources.owner);
    if (recreate) {
        /* A2: release both aliases before creating either new extent. */
        for (u32 i = 0; i < TRI_BAR_COUNT; ++i) {
            if (!ledger_surface_release(sids[i])) goto done;
            surface_created[i] = false;
        }
    }
    if (!display_capacity || recreate) {
        if (surface_created[0] || surface_created[1]) goto done;
        u32 created[TRI_BAR_COUNT];
        if (!ledger_surface_create(&sf, &created[0])) goto cleanup;
        live_sids[0] = created[0];
        surface_created[0] = true;
        gfx_surface_unready |= 1u << live_sids[0];
        if (sids_fixed && created[0] != fixed_sids[0]) goto cleanup;
        sf.role = LEDGER_ROLE_CLIENT;
        if (resources.ram_fallback) {
            sf.owner = client_owner;
            sf.backing = LEDGER_SB_RAM;
            sf.cache = LEDGER_CACHE_WB;
            if (!pgalloc_alloc_n_owner(sf.owner, sf.npages, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                                      pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &sf.first))
                goto cleanup;
            kmemset(P2V(sf.first * PAGE_SIZE), 0, display_bytes);
        }
        if (!ledger_surface_create(&sf, &created[1])) {
            if (resources.ram_fallback)
                (void)pgalloc_free_n_owner(sf.owner, sf.first, sf.npages);
            goto cleanup;
        }
        live_sids[1] = created[1];
        surface_created[1] = true;
        gfx_surface_unready |= 1u << live_sids[1];
        if (sids_fixed && created[1] != fixed_sids[1]) goto cleanup;
        if (!resources.ram_fallback && client_owner != resources.owner &&
            !ledger_surface_transfer(created[1], client_owner)) goto cleanup;
    } else {
        if (!ledger_surface_regen(resources.display_sid, &sf)) goto done;
        if (resources.ram_fallback) {
            const struct ledger_surface *client = &ledger_surfaces[resources.client_sid];
            sf.first = client->first;
            sf.owner = client->owner;
            sf.backing = LEDGER_SB_RAM;
            sf.cache = LEDGER_CACHE_WB;
        }
        if (!ledger_surface_regen(resources.client_sid, &sf)) goto done;
    }
    resources.display_sid = live_sids[0];
    resources.client_sid = live_sids[1];
    fixed_sids[0] = resources.display_sid;
    fixed_sids[1] = resources.client_sid;
    sids_fixed = true;
    display_capacity = display_bytes;
    if (final) capacity_final = true;
    gfx_surface_unready = (gfx_surface_unready & ~bits) | unready;
    resources.display = (struct tri_surface){
        .off = 0, .bytes = pitch * mode->vd, .pitch = pitch,
        .width = mode->hd, .height = mode->vd, .cpp = cpp, .format = format
    };
    resources.client_surface = resources.display;
    resources.client = resources.ram_fallback ?
        P2V(ledger_surfaces[resources.client_sid].first * PAGE_SIZE) : (u8 *)resources.lfb;
    resources.client_bytes = resources.client_surface.bytes;
    resources.generation = ledger_surfaces[resources.client_sid].gen;
    rc = TRI_OK;
    goto done;
cleanup:
    for (u32 i = TRI_BAR_COUNT; i-- > 0;) {
        u32 sid = live_sids[i];
        if (surface_created[i] && ledger_surface_release(sid)) surface_created[i] = false;
    }
    display_capacity = 0;
    resources.generation = 0;
    resources.client = 0;
    resources.client_bytes = 0;
    resources.display = resources.client_surface = (struct tri_surface){0};
done:
    /* Revocation can alter the caller's lease PTEs: reload even its old CR3. */
    paging_load_cr3(cr3);
    irq_restore(flags);
    return rc;
}

static u32 tri_bound(u32 base, u32 cap, unsigned long long next)
{
    u32 d = base & (0U - base);
    if (cap < d) d = cap;
    if (next - base < d) d = next - base;
    return d < 16 ? 0 : 1U << (31 - __builtin_clz(d));
}

int __attribute__((cold)) trident_collect(void)
{
    if (!boot_context()) return TRI_E_STATE;
    struct pci_dev dev;
    for (u32 i = 0;; ++i) {
        if (pci_get(i, &dev)) return TRI_E_DEVICE;
        if (dev.bus == TRI_PCI_BUS && dev.dev == TRI_PCI_SLOT && dev.fn == TRI_PCI_FUNCTION)
            break;
    }
    if (pci_header_layout(dev.header) != PCI_HDR_LAYOUT_DEVICE ||
        dev.vendor != TRI_PCI_VENDOR || dev.device != TRI_PCI_DEVICE) return TRI_E_DEVICE;
    u8 rev = pci_cfg_read8(dev.bus, dev.dev, dev.fn, PCI_CFG_REVISION_ID);
    if (rev != 0xd3) return TRI_E_DEVICE;
    unsigned long long next[TRI_RES_COUNT];
    for (u32 i = 0; i < TRI_RES_COUNT; ++i) {
        if (!dev.bar[i] || (dev.bar[i] & PCI_BAR_MEM_ATTR_MASK)) return TRI_E_RESOURCE;
        next[i] = 1ULL << 32;
    }
    /* Include other BARs on this endpoint and sized USB BARs, independent of RAW slots. */
    static const u8 counts[] = {PCI_CFG_BAR_COUNT, 2, 1};
    struct pci_dev d;
    for (u32 i = 0; !pci_get(i, &d); ++i) {
        u32 layout = pci_header_layout(d.header);
        if (layout > PCI_HDR_LAYOUT_CARDBUS) continue;
        for (u32 b = 0; b < counts[layout]; ++b) {
            u32 raw = d.bar[b], addr = raw & PCI_BAR_MEM_ADDR_MASK;
            int kind = pci_bar_kind(raw);
            if (kind == PCI_BAR_MEM64 && (b + 1 >= counts[layout] || d.bar[++b])) continue;
            if (kind < PCI_BAR_MEM32 || kind > PCI_BAR_MEM64) continue;
            for (u32 j = 0; j < TRI_RES_COUNT; ++j)
                if (addr > dev.bar[j] && addr < next[j]) next[j] = addr;
        }
    }
    static const u32 caps[] = {TRI_BAR0_DECODE_BYTES, TRI_BAR1_DECODE_BYTES, TRI_BAR2_UPPER};
    struct ledger_resource records[TRI_RES_COUNT];
    u32 ids[TRI_RES_COUNT], owner;
    for (u32 i = 0; i < TRI_RES_COUNT; ++i) {
        u32 base = dev.bar[i];
        widths[i] = tri_bound(base, caps[i], next[i]);
        u32 first = base / PAGE_SIZE;
        u32 end = ((unsigned long long)base + widths[i] + PAGE_SIZE - 1) / PAGE_SIZE;
        if (!widths[i] || pgalloc_range_has_ram(first, end)) return TRI_E_RESOURCE;
        records[i] = (struct ledger_resource){
            .raw_bar = base, .decode_first = first, .decode_end = end,
            .bdf = TRI_BDF, .vendor = dev.vendor, .device = dev.device,
            .bus = LEDGER_BUS_PCI, .revision = rev, .bar = i,
            .width_basis = LEDGER_WB_BARLEN_UPPER
        };
    }
    if (ledger_device_commit(DEVRES_GROUP_PCI(TRI_BDF), records, TRI_RES_COUNT, &owner, ids))
        return TRI_E_RESOURCE;
    resources.owner = owner;
    resources.pci = (struct trident_pci_info){
        .vendor = dev.vendor, .device = dev.device, .command = dev.command, .revision = rev,
        .bus = dev.bus, .slot = dev.dev, .function = dev.fn,
        .bar0 = dev.bar[0], .bar1 = dev.bar[1]
    };
    for (u32 i = 0; i < TRI_BAR_COUNT; ++i) {
        bases[i] = dev.bar[i];
        rids[i] = ids[i];
    }
    resources.bar0_rid = ids[0];
    resources.bar1_rid = ids[1];
    return 0;
}

int __attribute__((cold)) trident_map(void)
{
    if (!boot_context()) return TRI_E_STATE;
    if (attempted) return boot_rc;
    if (!resources.owner || !(resources.pci.command & PCI_CMD_MEM_ENABLE) ||
        bases[0] != TRI_BAR0_PHYS || bases[1] != TRI_BAR1_PHYS ||
        widths[0] < maps[0] || widths[1] < maps[1]) return TRI_E_RESOURCE;
    attempted = true;
    for (u32 i = 0; i < TRI_BAR_COUNT; ++i) {
        if (paging_map_phys(vas[i], bases[i], maps[i] / PAGE_SIZE, PAGE_RW | PTE_PCD))
            return boot_rc = TRI_E_MAP;
        mapped[i] = true;
        if (!ledger_resource_set_map(rids[i], bases[i] / PAGE_SIZE,
                                    (bases[i] + maps[i]) / PAGE_SIZE))
            return boot_rc = TRI_E_RESOURCE;
    }
    /* These are mapped VAs; the ledger and surfaces retain physical PFNs. */
    resources.lfb = (volatile u8 *)(uptr)vas[0];
    resources.regs = (volatile u8 *)(uptr)vas[1];
    resources.bar0_phys = bases[0]; resources.bar1_phys = bases[1];
    resources.decode_bytes = widths[0];
    resources.mapped_bytes = TRI_BAR0_DECODE_BYTES;
    resources.regs_bytes = TRI_REG_MAPPED_BYTES;
    /* prepare creates the provisional aliases; boot only reserves/maps. */
    resources.configure = configure;
    resources.ram_fallback = TRI_RAM_FALLBACK_DEFAULT;
    resources.ready = true;
    return 0;
}
