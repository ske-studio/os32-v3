/* PC-98 display provider: boot-time SURFACE reservation (⑥) and its tables.
 * (第 5 段 B5: sys/hal/gfx/gfx_core_surface.inc から移した。表の値・予約の順・BB の確保・
 * 識別と probe の区別は不変。世代・lease・公開の判定は gfx/ に残る。) */
#include "gfx_config.h"
#include "device_reservation.h"
#include "sys/dev/video/trident/trident_display.h"
#include "sys/dev/video/cirrus/cirrus_display.h"
#include "sys/platform/pc98/video/pc98_video.h"
#include "sys/platform/pc98/video/hal_emu.h"
#include "pc98.h"
#ifdef GFX_MEASURE_DIAG
#include "kdebug_resident_contract.h"
#endif
#include "display_provider.h"
#include "gf_production.h"
#include "gfx_internal.h"
#include "memmap.h"
#include "pgalloc.h"      /* 台帳: 予約・BB・SURFACE (TASK_T1_LEDGER §3-8) */
#include "paging.h"       /* paging_map_phys: ⑥ の窓の写像 */
#include "v86_bios.h"
#include "pegc.h"         /* PEGC の窓と BIOS ワークの番地 (⑥ の資源レコード) */
#include "wab_xe10.h"     /* Xe10 の窓の定数 (同上) */
#include "kstring.h"
#include "kprintf.h"
#include "geforce_module.h"   /* geforce_boot_reserve (weak) */

enum { GFX_RES_PEGC, GFX_RES_XE10_BANK, GFX_RES_XE10_LINEAR,
       GFX_RES_PEGC_ALT, GFX_RES_COUNT };
enum { GFX_SF_PC98, GFX_SF_PEGC, GFX_SF_CIRRUS_CLIENT,
       GFX_SF_CIRRUS_DISPLAY, GFX_SF_COUNT };
#define GFX_CAND_PEGC   1u
#define GFX_CAND_CIRRUS 2u
#define GFX_PFN(a)      ((u32)(a) / PAGE_SIZE)

/* 候補の資源レコード (1 レコード = decode 区間 1 組、B10)。並びは
 * raw_bar, decode_first/end, map_first/end, bdf, vendor, device, bus,
 * revision, bar, width_basis, boot_gen。Xe10 の 2 本は glue の定数 =
 * **NP21/W の窓の値で、実機 Xe10 の実測ではない** (GLUE_CONST)。 */
static const struct ledger_resource gfx_res[GFX_RES_COUNT] = {
    /* PEGC: 拡張グラフィックスのリニア窓 512KB (資料の値) */
    [GFX_RES_PEGC] = { 0, GFX_PFN(PEGC_LINEAR_BASE), GFX_PFN(PEGC_LINEAR_BASE + PEGC_LINEAR_SIZE),
      GFX_PFN(PEGC_LINEAR_BASE), GFX_PFN(PEGC_LINEAR_BASE + PEGC_LINEAR_SIZE),
      0, 0, 0, LEDGER_BUS_FIXED, 0, 0, LEDGER_WB_DATASHEET, 0, 0 },
    /* Xe10-bank: 銀行窓 32KB (写像しない) */
    [GFX_RES_XE10_BANK] = { 0, GFX_PFN(WAB_XE10_WIN_BASE), GFX_PFN(WAB_XE10_WIN_BASE + WAB_XE10_WIN_SIZE),
      0, 0, 0, 0, 0, LEDGER_BUS_CBUS, 0, 0, LEDGER_WB_GLUE_CONST, 0, 0 },
    /* Xe10-linear: decode 4MB、写像は描画に使う先頭 2MB */
    [GFX_RES_XE10_LINEAR] = { 0, GFX_PFN(WAB_XE10_LINEARWIN_BASE),
      GFX_PFN(WAB_XE10_LINEARWIN_BASE + WAB_XE10_LINEARWIN_DECODE),
      GFX_PFN(WAB_XE10_LINEARWIN_BASE),
      GFX_PFN(WAB_XE10_LINEARWIN_BASE + WAB_XE10_LINEARWIN_SIZE),
      0, 0, 0, LEDGER_BUS_CBUS, 0, 0, LEDGER_WB_GLUE_CONST, 0, 0 },
    /* PEGC-alt: 16MB システム空間を RAM にした機械の別名 (512KB)。 */
    [GFX_RES_PEGC_ALT] = { 0, GFX_PFN(PEGC_LINEAR_ALT_BASE), GFX_PFN(PEGC_LINEAR_ALT_BASE + PEGC_LINEAR_SIZE),
      GFX_PFN(PEGC_LINEAR_ALT_BASE), GFX_PFN(PEGC_LINEAR_ALT_BASE + PEGC_LINEAR_SIZE),
      0, 0, 0, LEDGER_BUS_FIXED, 0, 0, LEDGER_WB_DATASHEET, 0, 0 }
};

/* SURFACE の型板。plane offset は pitch × height (ページ丸めなし)。
 * RAM の first は確保した PFN で埋める。Cirrus の面の割り付け (表示面 = 窓の
 * 先頭、クライアント面 = その直後、同じ 300KB) は backend_cirrus.c の
 * STATIC_ASSERT が突き合わせる。 */
static const struct ledger_surface gfx_sf[GFX_SF_COUNT] = {
    [GFX_SF_PC98] = { .npages = GFX_PFN(MEM_GFX_BB_SIZE),
      .width = GFX_WIDTH, .height = GFX_HEIGHT, .pitch = GFX_BPL,
      .owner = LEDGER_OWNER_BOOT, .backing = LEDGER_SB_RAM,
      .backend = LEDGER_SF_PC98, .role = LEDGER_ROLE_CLIENT,
      .format = GFX_BB_PLANAR4, .planes = GVRAM_PLANES, .cache = LEDGER_CACHE_WB,
      .perm_max = LEDGER_PERM_RW,
      .plane_offset = {0, GFX_BPL * GFX_HEIGHT, 2 * GFX_BPL * GFX_HEIGHT,
                       3 * GFX_BPL * GFX_HEIGHT} },
    [GFX_SF_PEGC] = { .npages = GFX_PFN(MEM_GFX_BB8_SIZE), .width = MEM_GFX_BB8_WIDTH,
      .height = MEM_GFX_BB8_HEIGHT, .pitch = MEM_GFX_BB8_PITCH,
      .owner = LEDGER_OWNER_BOOT, .backing = LEDGER_SB_RAM,
      .backend = LEDGER_SF_PEGC, .role = LEDGER_ROLE_CLIENT,
      .format = GFX_BB_PACKED8, .planes = 1, .cache = LEDGER_CACHE_WB,
      .perm_max = LEDGER_PERM_RW },
    [GFX_SF_CIRRUS_CLIENT] = { .first = GFX_PFN(WAB_XE10_LINEARWIN_BASE + MEM_GFX_BB8_SIZE),
      .npages = GFX_PFN(MEM_GFX_BB8_SIZE), .width = MEM_GFX_BB8_WIDTH,
      .height = MEM_GFX_BB8_HEIGHT, .pitch = MEM_GFX_BB8_PITCH,
      .owner = LEDGER_OWNER_BOOT, .backing = LEDGER_SB_MMIO,
      .backend = LEDGER_SF_CIRRUS, .role = LEDGER_ROLE_CLIENT,
      .format = GFX_BB_PACKED8, .planes = 1, .cache = LEDGER_CACHE_UC,
      .perm_max = LEDGER_PERM_RW },
    [GFX_SF_CIRRUS_DISPLAY] = { .first = GFX_PFN(WAB_XE10_LINEARWIN_BASE), .npages = GFX_PFN(MEM_GFX_BB8_SIZE),
      .width = MEM_GFX_BB8_WIDTH, .height = MEM_GFX_BB8_HEIGHT,
      .pitch = MEM_GFX_BB8_PITCH, .owner = LEDGER_OWNER_KERNEL,
      .backing = LEDGER_SB_MMIO, .backend = LEDGER_SF_CIRRUS,
      .role = LEDGER_ROLE_DISPLAY, .format = GFX_BB_PACKED8,
      .planes = 1, .cache = LEDGER_CACHE_UC, .perm_max = LEDGER_PERM_RW }
};

/* PC98 is always a candidate: even explicit PEGC/Cirrus falls back to it.
 * One record per discontiguous plane. PLANAR4 describes the pixel layout;
 * planes=1 describes this record. Do not clear device padding (32000..32767).
 * DISPLAY permissions are granted only by the authorized lease entry. */
static const u32 gfx_display_planes[GVRAM_PLANES] = {
    VRAM_PLANE_B, VRAM_PLANE_R, VRAM_PLANE_G, VRAM_PLANE_I
};
static const struct ledger_surface gfx_planar_display = {
    .npages = GFX_PFN(GVRAM_PLANE_SIZE),
    .width = GFX_WIDTH, .height = GFX_HEIGHT, .pitch = GFX_BPL,
    .owner = LEDGER_OWNER_KERNEL, .backing = LEDGER_SB_VRAM,
    .backend = LEDGER_SF_PC98, .role = LEDGER_ROLE_DISPLAY,
    .format = GFX_BB_PLANAR4, .planes = 1, .cache = LEDGER_CACHE_UC,
    .perm_max = LEDGER_PERM_RW
};

static const struct ledger_surface gfx_pegc_display = {
    .first = GFX_PFN(PEGC_LINEAR_BASE), .npages = GFX_PFN(PEGC_FB_SIZE_480),
    .width = MEM_GFX_BB8_WIDTH, .height = MEM_GFX_BB8_HEIGHT, .pitch = MEM_GFX_BB8_PITCH,
    .owner = LEDGER_OWNER_KERNEL, .backing = LEDGER_SB_VRAM,
    .backend = LEDGER_SF_PEGC, .role = LEDGER_ROLE_DISPLAY,
    .format = GFX_BB_PACKED8, .planes = 1, .cache = LEDGER_CACHE_UC,
    .perm_max = LEDGER_PERM_RW
};

/* RO until e9/e11: the last attr page also contains memory switches. */
static const struct ledger_surface system_tvram = {
    .first = GFX_PFN(TVRAM_CHAR_BASE),
    .npages = GFX_PFN(TVRAM_CG_WINDOW - TVRAM_CHAR_BASE),
    .width = TVRAM_COLS, .height = TVRAM_ROWS, .pitch = TVRAM_BPR,
    .owner = LEDGER_OWNER_KERNEL, .backing = LEDGER_SB_VRAM,
    .role = LEDGER_ROLE_TVRAM, .format = LEDGER_FMT_TEXT,
    .planes = 2, .cache = LEDGER_CACHE_UC, .perm_max = LEDGER_PERM_RO,
    .plane_offset = {0, TVRAM_ATTR_BASE - TVRAM_CHAR_BASE}
};

/* 資源レコード i がどの候補のものか。 */
static u32 gfx_cand_of(u32 i)
{
    return i == GFX_RES_XE10_BANK || i == GFX_RES_XE10_LINEAR ? GFX_CAND_CIRRUS : GFX_CAND_PEGC;
}

/* 固定窓の識別は表示希望値に依存しない。 */
static u32 gfx_identify_candidates(void)
{
    u32 m = 0;
    if (!(v86_bios_real_lowmem()[PEGC_BIOS_ARCH_FLAG] & PEGC_BIOS_ARCH_EXTGFX)) return 0;
    if (pegc_identify && pegc_identify())
        m |= GFX_CAND_PEGC;
    if (cirrus_identify && cirrus_identify())
        m |= GFX_CAND_CIRRUS;
    return m;
}

/* cold: 起動時に 1 回だけ走るので速さより大きさで組ませる (カーネルの予算、
 * TASK_T1_LEDGER §4-5-R)。判定は変わらない。 */
void __attribute__((cold)) display_provider_boot_reserve(int pref, void (*bind_client)(void))
{
    struct ledger_resource rec[GFX_RES_COUNT];
    struct ledger_surface sf;
    const struct ledger_resource *r;
    u32 src[GFX_RES_COUNT], ids[GFX_RES_COUNT], owner, n = 0;
    u32 i, pfn = 0, display_fail = 0;
    u32 cand = gfx_identify_candidates(), m = cand;
    u32 resource_ids[GFX_RES_COUNT];
    for (i = 0; i < GFX_RES_COUNT; ++i) {
        resource_ids[i] = LEDGER_MAX_RESOURCES;
        if (!(m & gfx_cand_of(i))) continue;
        src[n] = i;
        rec[n] = gfx_res[i];
        rec[n].map_first = rec[n].map_end = 0;
        ++n;
    }
    if (n && ledger_device_commit(DEVRES_GROUP_FIXED, rec, n, &owner, ids)) m = 0;
    if (m) for (i = 0; i < n; ++i) resource_ids[src[i]] = ids[i];
    int gf = geforce_collect && !geforce_collect();
    if (pref == LEDGER_SF_GEFORCE && geforce_collect && !gf)
        kprintf(KLOG_ATTR, "[gfx] geforce boot_reserve failed\n");
    int rc = 0;
    int tri = trident_collect && !(rc = trident_collect());
    if (pref == LEDGER_SF_TRIDENT && rc)
        kprintf(KLOG_ATTR, "[gfx] trident stage=collect rc=%d\n", rc);
    /* PCI の装置が有る機械では hal-emu を探さない。 */
    int emu = hal_emu_detect && (pref == LEDGER_SF_HAL_EMU ||
              (pref == GFX_PREF_AUTO && !gf && !tri)) && hal_emu_detect();
    /* auto は PCI の装置、hal-emu の順に選ぶ。Cirrus と PEGC の順は後の probe が決める。 */
    if (pref == GFX_PREF_AUTO && (gf || tri || emu)) {
        pref = gf ? LEDGER_SF_GEFORCE : tri ? LEDGER_SF_TRIDENT : LEDGER_SF_HAL_EMU;
        gfx_set_backend_pref(pref);
        kprintf(KLOG_ATTR, "[gfx] auto -> %s\n", gf ? "geforce" : tri ? "trident" : "hal_emu");
    }
    if (pref == LEDGER_SF_GEFORCE && gf_production_select) gf_production_select();
    /* 3. 写像範囲だけを supervisor + PCD。落ちた候補は外す (予約は残る)。 */
    for (i = 0; i < GFX_RES_COUNT; i++) {
        r = &gfx_res[i];
        if (resource_ids[i] == LEDGER_MAX_RESOURCES)
            m &= ~gfx_cand_of(i);
        else if ((m & gfx_cand_of(i)) && r->map_first < r->map_end &&
            paging_map_phys(r->map_first * PAGE_SIZE, r->map_first * PAGE_SIZE,
                            r->map_end - r->map_first, PAGE_RW | PTE_PCD) != 0)
            m &= ~gfx_cand_of(i);
        else if ((m & gfx_cand_of(i)) && resource_ids[i] < LEDGER_MAX_RESOURCES) {
            if (!ledger_resource_set_map(resource_ids[i], r->map_first, r->map_end))
                m &= ~gfx_cand_of(i);
        }
    }
    gf = gf && pref == LEDGER_SF_GEFORCE && geforce_map && !geforce_map();
    if (tri && pref == LEDGER_SF_TRIDENT && trident_map) {
        rc = trident_map();
        if (rc) kprintf(KLOG_ATTR, "[gfx] trident stage=map rc=%d\n", rc);
    }
    if (pref != GFX_PREF_AUTO)
        m &= pref == LEDGER_SF_PEGC ? GFX_CAND_PEGC :
             pref == LEDGER_SF_CIRRUS ? GFX_CAND_CIRRUS : 0;

    u32 sid;
    if (m & GFX_CAND_PEGC) {
        sf = gfx_sf[GFX_SF_PEGC];
        if (!ledger_surface_create(&gfx_pegc_display, &sid)) {
            display_fail++;
            m &= ~GFX_CAND_PEGC;
        } else {
            if (pgalloc_alloc_n_owner(sf.owner, sf.npages, GFX_PFN(MEM_PHYS_EXEC_FLOOR),
                                      pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &sf.first)) {
                kmemset(P2V(sf.first * PAGE_SIZE), 0, MEM_GFX_BB8_SIZE);
                if (ledger_surface_create(&sf, 0)) pfn = sf.first;
                else (void)pgalloc_free_n_owner(sf.owner, sf.first, sf.npages);
            }
            if (!pfn) {
                (void)ledger_surface_release(sid);
                m &= ~GFX_CAND_PEGC;
            }
        }
    }
    sf = gfx_sf[GFX_SF_PC98];
    if (pgalloc_alloc_n_owner(sf.owner, sf.npages, GFX_PFN(MEM_POOL_BASE),
                              pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &sf.first)) {
        kmemset(P2V(sf.first * PAGE_SIZE), 0, MEM_GFX_BB_SIZE);
        if (!ledger_surface_create(&sf, 0))
            (void)pgalloc_free_n_owner(sf.owner, sf.first, sf.npages);
    }
    if (m & GFX_CAND_CIRRUS) {
        if (!ledger_surface_create(&gfx_sf[GFX_SF_CIRRUS_CLIENT], &sid))
            m &= ~GFX_CAND_CIRRUS;
        else if (!ledger_surface_create(&gfx_sf[GFX_SF_CIRRUS_DISPLAY], 0)) {
            (void)ledger_surface_release(sid);
            m &= ~GFX_CAND_CIRRUS;
        }
    }
    bind_client();
    for (i = 0; i < GVRAM_PLANES; i++) {
        sf = gfx_planar_display;
        sf.first = GFX_PFN(gfx_display_planes[i]);
        if (!ledger_surface_create(&sf, 0)) display_fail++;
    }
    (void)ledger_surface_create(&system_tvram, 0);
    /* GF and PEGC are mutually exclusive boot candidates. */
    if (gf && geforce_boot_reserve) {
        if (!geforce_boot_reserve())
            kprintf(KLOG_ATTR, "[gfx] geforce boot_reserve failed\n");
    }
    if (emu && !hal_emu_boot_reserve())
        kprintf(KLOG_ATTR, "[gfx] hal_emu boot_reserve failed\n");
    /* 6. */
    ledger_arena_freeze();
    kprintf(KLOG_ATTR, "[gfx] ledger cand=%u ok=%u display_fail=%u bb=%x top=%x\n", cand, m, display_fail,
            pfn * PAGE_SIZE, ledger_arena_top() * PAGE_SIZE);
#ifdef GFX_MEASURE_DIAG
    if (kdebug.state == KDEBUG_RUNNING) (void)ledger_selfcheck("gfx");
#endif
}

/* DISPLAY の SURFACE の記録の数: 標準 planar は不連続な 4 プレーンを 1 枚ずつ。 */
u32 display_provider_display_records(u32 ledger_backend)
{
    return ledger_backend == LEDGER_SF_PC98 ? GVRAM_PLANES : 1;
}

u32 display_provider_display_first(u32 plane)
{
    return GFX_PFN(gfx_display_planes[plane]);
}
