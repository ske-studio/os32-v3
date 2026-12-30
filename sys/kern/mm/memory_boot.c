#include "memory_boot.h"
#include "pgalloc.h"
#include "memmap.h"
#include "../../include/platform_memory.h"

/* The loader samples one dword per 512KiB, including F00000/F80000.
 * Writable device memory can pass that test: it does NOT establish RAM in
 * [15,16)MiB. Restrict this legacy provider's admitted extent, not a blanket
 * MMIO hole policy. The unproven tail stays UNKNOWN for the device broker;
 * RAM at/above MEM_HIGH_RAM_BASE comes from memory_boot_detect instead.
 * Keep the raw sys_mem_kb report unchanged; sys freezes the safe tail. */
/* Spare workspace page kept for later device windows, on top of the identity
 * PTs that high RAM needs. High-RAM machines also reserve the GF map
 * PTs. FIXED low-memory boots retain their one-page workspace. */
#define MEMORY_BOOT_WORKSPACE_PAGES 1UL
/* FIXED 型の置き場 (TASK_T1_LEDGER §3-3): [MEM_LEDGER_META_BASE,
 * MEM_LEDGER_META_END) = metadata 2 ページ + workspace 1 ページ。低位 RAM の
 * 末尾に metadata + workspace を置くと下端が MEM_PHYS_WORKSPACE_FLOOR を割る構成
 * (低位 RAM の上端が MEMORY_BOOT_FIXED_MAX_TOP 以下 = 8MB・9MB・12MB) だけが
 * ここを使う。高位 RAM は無い (低位が 15MB 未満なら高位は存在しない)。 */
#define MEMORY_BOOT_FIXED_META_PAGES 2UL
#define MEMORY_BOOT_FIXED_FIRST      (MEM_LEDGER_META_BASE / PAGE_SIZE)
#define MEMORY_BOOT_FIXED_WS_FIRST   (MEMORY_BOOT_FIXED_FIRST + \
                                      MEMORY_BOOT_FIXED_META_PAGES)
#define MEMORY_BOOT_FIXED_WS_END     (MEM_LEDGER_META_END / PAGE_SIZE)
/* FIXED になる低位上端 (PFN) の最大。1 つ上から ARENA_TOP に入る
 * (3,074 / 3,075 PFN の境界、§3-3)。 */
#define MEMORY_BOOT_FIXED_MAX_TOP    (MEM_PHYS_WORKSPACE_FLOOR / PAGE_SIZE + \
                                      MEMORY_BOOT_FIXED_META_PAGES + \
                                      MEMORY_BOOT_WORKSPACE_PAGES - 1)
/* Addresses come from BSS symbols; os32.ld checks alignment/containment.
 * Only the constant capacity belongs in a C static assertion. */
STATIC_ASSERT(MEM_LEDGER_META_SIZE ==
              (MEMORY_BOOT_FIXED_META_PAGES + MEMORY_BOOT_WORKSPACE_PAGES) * PAGE_SIZE,
              ledger_backing_is_meta_plus_ws);
/* 低メモリ型の metadata (L1 の bitmap 2 面 + owner と pin 各 1B/PFN) は
 * 常に 2 ページに入る (上端 3,074 PFN で 776 + 6,148 = 6,924B)。式は
 * pgalloc_metadata_bytes と同じ PGALLOC_META_BYTES。 */
STATIC_ASSERT(PGALLOC_META_BYTES(MEMORY_BOOT_FIXED_MAX_TOP) <=
              MEMORY_BOOT_FIXED_META_PAGES * PAGE_SIZE,
              ledger_fixed_metadata_fits);
/* Small boot-owned model: never publish a caller's stack object. */
static struct physmem boot_memory;
/* End PFN (exclusive) of RAM that memory_boot_detect actually CONFIRMED above
 * MEM_HIGH_RAM_BASE; 0 until then. The loader's mem_kb is a hint and on its
 * own never promotes a single high page — only a verified attestation does. */
static u32 boot_high_end;
static u32 boot_high_used, boot_hole_pages;

u32 memory_boot_high_end(void)
{
    return boot_high_used;
}

static u32 memory_boot_high_trim(u32 end)
{
    struct platform_memory_span h;
    u32 before;
    do {
        before = end;
        for (u32 i = 0; platform_memory_high_hole(i, &h) && h.first < end; i++)
            if (end <= h.end) end = h.first;
    } while (end != before);
    return end > platform_memory_geometry.high_first / PAGE_SIZE ? end : 0;
}

/* 実 RAM の合計 (KB)。memory_boot_init が最後に確定させる。0 = 未初期化。
 * 上端 (sys_mem_kb) との差が「RAM にならない番地」= 15-16MB システム空間。 */
static u32 boot_ram_kb;
static u32 boot_meta_first, boot_meta_end;

/* Keep the loader report when no high RAM was confirmed. A later failed
 * probe must not erase an earlier attestation. */
u32 memory_boot_detect(u32 mem_kb)
{
    u32 end = platform_memory_probe_high();
    if (!end) return mem_kb;
    boot_high_end = end;
    return end * (PAGE_SIZE / KIB);
}

/* workspace が要るページ数 = 恒等 PT (ブート窓 PAGING_BOOT_MAP_SIZE より上の
 * PDE 1 枚につき 1 枚) + 通常のデバイス窓 1 枚 + 高位 RAM 時の GF 窓の分。 */
static u32 memory_boot_workspace_pages(u32 limit)
{
    u32 pages;
    pages = MEMORY_BOOT_WORKSPACE_PAGES;
    if (limit) pages += GF_PRODUCTION_PT_PAGES;
    if (limit > PAGING_BOOT_MAP_SIZE / PAGE_SIZE)
        pages += (limit + PTE_COUNT - 1) / PTE_COUNT - PAGING_BOOT_PT_COUNT;
    return pages;
}

/* 表 (L1 の bitmap 2 面 + L2 の owner + pin + workspace) が要るページ数の合計。 */
static u32 memory_boot_table_pages(u32 limit)
{
    u32 pages;
    pages = (PGALLOC_META_BYTES(limit) + PAGE_SIZE - 1) / PAGE_SIZE;
    return pages + memory_boot_workspace_pages(limit);
}

/* 高位 RAM を覆う表を置けるのは「アプリ帯の最大上端より上、15MB システム
 * 空間より下」の低位 RAM だけ (workspace >= MEM_PHYS_WORKSPACE_FLOOR は、2 枚
 * PDE のアプリが master のページテーブルを USER で恒等マップして任意物理を
 * 書けてしまうのを防ぐ不変条件)。この帯の広さが、表で覆える RAM の量を
 * 決める。owner・pin 各 1B/PFN と恒等 PT、デバイス窓 PT を含むため、
 * 登録上限 MEM_PHYS_RAM_CEILING (2GB、D11) より先にこの帯が満杯に
 * なりうる。置ける量を超えた RAM は登録しない。 */
static u32 memory_boot_high_fit(u32 high_end, u32 top)
{
    u32 room, base;
    base = platform_memory_geometry.high_first / PAGE_SIZE;
    if (top <= MEM_PHYS_WORKSPACE_FLOOR / PAGE_SIZE) return 0;
    room = top - MEM_PHYS_WORKSPACE_FLOOR / PAGE_SIZE;
    while (high_end > base && memory_boot_table_pages(high_end) > room)
        high_end -= PTE_COUNT;
    return high_end > base ? high_end : 0;
}

/* 検出した 16MB 超の RAM をモデルへ登録する。RAM にならない番地
 * (15-16MB のシステム空間、OS が割り当てるデバイス窓の帯、最上位の ROM /
 * PCI MMIO) は予約として明示的に抜く。窓の帯と最上位の帯は隣り合うので
 * [MEM_PHYS_RAM_CEILING, 4GB) を 1 回で MMIO にする。
 * 0 = モデル不変の失敗 (呼び出し側は fail-stop)。 */
static int memory_boot_add_high(u32 high_end)
{
    if (!(physmem_exclude(&boot_memory, platform_memory_geometry.system_first / PAGE_SIZE,
                           platform_memory_geometry.system_end / PAGE_SIZE, PHYSMEM_RESERVED) &&
           physmem_exclude(&boot_memory, platform_memory_geometry.ram_ceiling / PAGE_SIZE,
                           PHYSMEM_MAX_PFN, PHYSMEM_MMIO) &&
           physmem_add_trusted(&boot_memory, platform_memory_geometry.high_first / PAGE_SIZE,
                               high_end, PHYSMEM_SOURCE_MACHINE))) return 0;
    struct platform_memory_span h;
    for (u32 i = 0; platform_memory_high_hole(i, &h) && h.first < high_end; i++) {
        if (!physmem_exclude(&boot_memory, h.first, h.end, PHYSMEM_RESERVED)) return 0;
        boot_hole_pages += h.end - h.first;
    }
    return 1;
}

/* 登録した span の合計 (KB)。低位は [0, admitted_kb)、高位は
 * [MEM_HIGH_RAM_BASE, high_end)。15-16MB のシステム空間はどちらの span にも
 * 入らないので、ここで自然に落ちる (引き算の特例は書かない)。
 * high_end が高位帯に届いていなければ高位は 0 ページ。 */
static u32 memory_boot_sum_kb(u32 admitted_kb, u32 high_end)
{
    u32 base;
    base = platform_memory_geometry.high_first / PAGE_SIZE;
    if (high_end <= base) return admitted_kb;
    return admitted_kb + (high_end - base - boot_hole_pages) * (PAGE_SIZE / KIB);
}

STATIC_ASSERT(MEM_DMA_POOL_END < MEM_SYSTEM_SPACE_BASE, dma_below_system_space);

int memory_boot_admit_system(void)
{
    if (!pgalloc_admit_late(MEM_SYSTEM_SPACE_BASE / PAGE_SIZE,
                            MEM_SYSTEM_SPACE_END / PAGE_SIZE)) return 0;
    boot_ram_kb += (MEM_SYSTEM_SPACE_END - MEM_SYSTEM_SPACE_BASE) / KIB;
    return 1;
}

u32 memory_boot_ram_kb(void)
{
    return boot_ram_kb;
}

/* 区間の表に載せる固定用途 (TASK_T1_LEDGER §3-3 ③)。番地は memmap.h の
 * 正典から引く。bootinfo は起動時に保存済み。固定 PD/PT は
 * shell heap 後方の画像外区間として専用の行に登録する。 */
#define MB_PFN(a) ((u16)((a) / PAGE_SIZE))
STATIC_ASSERT(MEM_BIOS_ROM_END + 1 == KERNEL_LOAD_ADDR, bios_rom_ends_at_kernel);
STATIC_ASSERT(MEM_SHELL_BAND_END + 1 == MEM_POOL_BASE, fixed_regions_end_at_pool);
STATIC_ASSERT(MEM_SHELL_BAND_END / PAGE_SIZE < 0x10000UL, fixed_regions_fit_u16);

/* Symbol-derived byte intervals are built at runtime. The linker and paging
 * validate the chain; refuse reversed/unaligned ranges, omit empty ones. */
static int memory_boot_fixed_region(u32 first, u32 end)
{
    if (first > end || ((first | end) & (PAGE_SIZE - 1))) return 0;
    return first == end || ledger_register_region(LEDGER_R_FIXED,
        LEDGER_OWNER_KERNEL, first / PAGE_SIZE, end / PAGE_SIZE,
        LEDGER_CACHE_WB, LEDGER_RF_PERMANENT);
}

/* Available only after a successful boot. Short RAM leaves no DMA region;
 * conflicting reservations make memory_boot_init fail instead. */
int memory_boot_dma_available(void)
{
    for (u32 i = 0; i < ledger_region_count; i++)
        if (ledger_regions[i].type == LEDGER_R_DMA &&
            ledger_regions[i].first == MEM_DMA_POOL_BASE / PAGE_SIZE &&
            ledger_regions[i].end == (MEM_DMA_POOL_END + 1) / PAGE_SIZE)
            return 1;
    return 0;
}

/* ======================================================================== */
/*  集積域・同梱域の規則 (TASK_T1_LEDGER §3-3 ③、MEMMAP_V3 §4-5)             */
/*                                                                          */
/*  [first, end) (PFN) はローダが bootinfo で申告した同梱エントリの範囲。     */
/*  0, 0 = 申告なし。申告があれば同梱域 MEM_BOOT_BUNDLE_* を丸ごと owner =    */
/*  bundle で押さえ、BUNDLE の区間を登録する (中身は後で ledger_transfer で  */
/*  モジュールへ、R7)。申告が同梱域の外にかかれば拒否 (何も変えない)。       */
/*  集積域は memory_boot_init で未展開のときだけ予約する。   */
/*  T1 の時点ではローダがどちらも使わない (bootinfo に申告の欄 */
/*  が無い) ので、起動では常に申告なし。規則はホスト試験で見る。1 = 成功。   */
/* ======================================================================== */
int memory_boot_boot_areas(u32 first, u32 end)
{
    u32 lo, hi, pfn;
    lo = MEM_BOOT_BUNDLE_BASE / PAGE_SIZE;
    hi = lo + MEM_BOOT_BUNDLE_SIZE / PAGE_SIZE;
    if (!first && !end) return 1;
    if (first >= end || first < lo || end > hi) return 0;
    /* 同梱域の全ページが空きの RAM であるときだけ丸ごと取れる (取れた範囲が
     * そのまま区間になるので、失敗時の巻き戻しも正確)。 */
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_BUNDLE, (int)(hi - lo), lo, hi,
                               LEDGER_BOTTOM_UP, &pfn)) return 0;
    if (ledger_register_region(LEDGER_R_BUNDLE, LEDGER_OWNER_BUNDLE, lo, hi,
                               LEDGER_CACHE_WB, 0)) return 1;
    (void)pgalloc_free_n_owner(LEDGER_OWNER_BUNDLE, lo, (int)(hi - lo));
    return 0;
}

/* 区間の表の初期化 (③ の最後、live AS 0)。top = 低位 RAM の上端 (PFN)、
 * ws_first = ARENA_TOP の workspace の先頭 (0 = FIXED 型)。0 = 失敗。 */
static int memory_boot_regions(u32 top, u32 ws_first)
{
    /* Runtime initializer: the platform description is static const.
     * Preserve the low WB row, device UC row, then symbol-derived rows. */
    const struct {
        u16 first, end;
        u8 type, owner, cache, pad;
    } memory_boot_fixed[] = {
        /* V86_LOW: all 160 PFNs stay reserved, including page0 and mailbox. */
        { 0, MB_PFN(MEM_CONV_END),
          LEDGER_R_FIXED, LEDGER_OWNER_KERNEL, LEDGER_CACHE_WB, 0 },
        /* VRAM と BIOS ROM */
        { MB_PFN(platform_memory_attributes.low_device.first),
          MB_PFN(platform_memory_attributes.low_device.end),
          LEDGER_R_FIXED, LEDGER_OWNER_KERNEL, LEDGER_CACHE_UC, 0 },
    };
    u32 i;
    for (i = 0; i < sizeof(memory_boot_fixed) / sizeof(memory_boot_fixed[0]); i++)
        if (!ledger_register_region(memory_boot_fixed[i].type,
                                    memory_boot_fixed[i].owner,
                                    memory_boot_fixed[i].first,
                                    memory_boot_fixed[i].end,
                                    memory_boot_fixed[i].cache,
                                    LEDGER_RF_PERMANENT)) return 0;
    const u32 fixed[][2] = {
        { KERNEL_LOAD_ADDR, MEM_LEDGER_META_BASE },
        { MEM_LEDGER_META_BASE, MEM_LEDGER_META_END },
        { MEM_LEDGER_META_END, MEM_SHM_RESV_START },
        { MEM_FIXED_PAGING_GUARD_BASE, MEM_FIXED_PAGING_BASE },
        { MEM_FIXED_PAGING_BASE, MEM_FIXED_PAGING_FRAME_END },
        { MEM_STACK_GUARD, MEM_SHELL_LOAD_ADDR },
        { MEM_SHELL_LOAD_ADDR, MEM_POOL_BASE },
    };
    for (i = 0; i < sizeof(fixed) / sizeof(fixed[0]); i++)
        if (!memory_boot_fixed_region(fixed[i][0], fixed[i][1])) return 0;
    /* ARENA_TOP 型の backing (workspace + metadata、低位 RAM の末尾) */
    if (ws_first && !ledger_register_region(LEDGER_R_FIXED, LEDGER_OWNER_KERNEL,
                                            ws_first, top, LEDGER_CACHE_WB,
                                            LEDGER_RF_PERMANENT)) return 0;
    /* RAM でない背景: 15〜16MB のシステム空間と [2GB, 4GiB) */
    return ledger_register_region(LEDGER_R_BACKGROUND, LEDGER_OWNER_KERNEL,
                                  platform_memory_geometry.system_first / PAGE_SIZE,
                                  platform_memory_geometry.system_end / PAGE_SIZE,
                                  LEDGER_CACHE_UC, LEDGER_RF_PERMANENT) &&
           ledger_register_region(LEDGER_R_BACKGROUND, LEDGER_OWNER_KERNEL,
                                  platform_memory_geometry.ram_ceiling / PAGE_SIZE,
                                  PHYSMEM_MAX_PFN, LEDGER_CACHE_UC,
                                  LEDGER_RF_PERMANENT) &&
           memory_boot_boot_areas(0, 0);
}

int memory_boot_init(u32 mem_kb)
{
    struct pgalloc_layout layout;
    u32 admitted_kb, top, pages, ws_pages, high_end;
    if (MEM_SHM_RESV_START > MEM_FIXED_PAGING_GUARD_BASE) return 0;
    admitted_kb = mem_kb;
    if (admitted_kb > platform_memory_geometry.legacy_end / KIB)
        admitted_kb = platform_memory_geometry.legacy_end / KIB;
    physmem_bootstrap_legacy(&boot_memory, admitted_kb);
    top = physmem_legacy_end(&boot_memory);
    /* 16MB 超は別の供給源 (memory_boot_detect が検証した量) から来る。
     * legacy アリーナ (exec の連続帯) はこれに影響されない。2GB 以上は
     * RAM として登録しない (D11。detect の頭打ちと同じ上限を重ねて守る)。 */
    high_end = boot_high_end;
    if (high_end > platform_memory_geometry.ram_ceiling / PAGE_SIZE)
        high_end = platform_memory_geometry.ram_ceiling / PAGE_SIZE;
    high_end = high_end > platform_memory_geometry.high_first / PAGE_SIZE ?
               memory_boot_high_trim(memory_boot_high_fit(high_end, top)) : 0;
    boot_hole_pages = 0;
    boot_high_used = high_end;
    if (high_end && !memory_boot_add_high(high_end)) return 0;
    boot_ram_kb = memory_boot_sum_kb(admitted_kb, high_end);
    layout.capacity = pgalloc_metadata_bytes(&boot_memory);
    pages = layout.capacity / PAGE_SIZE;
    ws_pages = memory_boot_workspace_pages(high_end);
    if (!pages) return 0;
    /* 置き場の 2 択 (TASK_T1_LEDGER §3-3)。legacy の pgalloc_init への
     * fallback は撤去した (D32): どの構成もモデル経路を通る。
     * ARENA_TOP: 低位 RAM の末尾に置いても下端が MEM_PHYS_WORKSPACE_FLOOR 以上
     * (2 枚 PDE のアプリが workspace を USER で恒等写像できない — 帯は 4MB
     * 単位で伸びるので、既定の上端 0x800000 ではなく最大の上端で見る)。
     * FIXED: それ以外 (低位の上端が MEMORY_BOOT_FIXED_MAX_TOP 以下)。 */
    if (top >= pages + ws_pages &&
        top - pages - ws_pages >= MEM_PHYS_WORKSPACE_FLOOR / PAGE_SIZE) {
        layout.kind = PGALLOC_BACKING_ARENA_TOP;
        layout.metadata_first = top - pages;
        layout.metadata = P2V(layout.metadata_first * PAGE_SIZE);
        layout.workspace_end = layout.metadata_first;
        layout.workspace_first = layout.workspace_end - ws_pages;
    } else {
        /* 高位 RAM があれば memory_boot_high_fit が ARENA_TOP に収まる量に
         * 丸めているので、ここへは来ない。来たら模型が壊れている。 */
        if (high_end || pages > MEMORY_BOOT_FIXED_META_PAGES ||
            ws_pages > MEMORY_BOOT_FIXED_WS_END - MEMORY_BOOT_FIXED_WS_FIRST)
            return 0;
        /* core 内の既存写像を検査する。 */
        if (!paging_map_ledger_backing()) return 0;
        layout.kind = PGALLOC_BACKING_FIXED;
        layout.metadata_first = MEMORY_BOOT_FIXED_FIRST;
        layout.metadata = P2V(MEM_LEDGER_META_BASE);
        layout.workspace_first = MEMORY_BOOT_FIXED_WS_FIRST;
        layout.workspace_end = MEMORY_BOOT_FIXED_WS_END;
    }
    boot_meta_first = layout.kind == PGALLOC_BACKING_ARENA_TOP ? layout.workspace_first : 0;
    boot_meta_end = layout.kind == PGALLOC_BACKING_ARENA_TOP ? top : 0;
    /* These calls verify real PTEs before touching metadata/workspace/hot.
     * Once attempted, failure is fatal (the caller fail-stops). */
    if (!sys_memory_bootstrap_model(&boot_memory, &layout, paging_verify_identity))
        return 0;
    if (!sys_memory_stage_online()) return 0;
    if (platform_boot_staging_in_use()) {
        u32 first = MEM_BOOT_STAGING_BASE / PAGE_SIZE;
        u32 pages = MEM_BOOT_STAGING_SIZE / PAGE_SIZE;
        u32 pfn;
        if (!pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, pages, first, first + pages,
                                   LEDGER_BOTTOM_UP, &pfn)) return 0;
    }
    return memory_boot_regions(top, layout.kind == PGALLOC_BACKING_ARENA_TOP ?
                                    layout.workspace_first : 0);
}

u32 memory_boot_slack_first(void)
{
    return MEM_SHM_RESV_START / PAGE_SIZE;
}

static u32 memory_page_overlap(u32 first, u32 end, u32 lo, u32 hi)
{
    if (first < lo) first = lo;
    if (end > hi) end = hi;
    return end > first ? end - first : 0;
}

void memory_boot_count_pages(const struct memory_page_input *in,
                             struct memory_page_counts *out)
{
    const u32 slack_first = MEM_SHM_RESV_START / PAGE_SIZE;
    const u32 slack_end = MEM_FIXED_PAGING_GUARD_BASE / PAGE_SIZE;
    struct memory_page_counts c = {0};
    c.slack = slack_end - slack_first;
    c.pool = in->allocator_pages - c.slack;
    c.bb = in->bb_pages;
    c.pool -= c.bb;
    c.kdebug = in->kdebug_pages;
    u32 debug_slack = memory_page_overlap(in->kdebug_first,
        in->kdebug_first + in->kdebug_pages, slack_first, slack_end);
    c.slack -= debug_slack;
    c.pool -= c.kdebug - debug_slack;
    for (u32 i = 0; i < in->region_count; i++) {
        const struct ledger_region *r = &in->regions[i];
        if (r->type == LEDGER_R_BACKGROUND) continue;
        u32 n = memory_page_overlap(r->first, r->end, 0, in->low_end) +
            memory_page_overlap(r->first, r->end,
                                platform_memory_geometry.high_first / PAGE_SIZE, in->high_end);
        if (r->type == LEDGER_R_FIXED) {
            u32 meta = memory_page_overlap(r->first, r->end,
                MEM_LEDGER_META_BASE / PAGE_SIZE, MEM_LEDGER_META_END / PAGE_SIZE) +
                memory_page_overlap(r->first, r->end, in->meta_first, in->meta_end);
            c.meta += meta;
            c.fixed += n - meta;
        } else {
            c.other += n; /* DMA, bundle, RAM device reservations. */
        }
        /* Non-permanent boot regions (e.g. bundle) still belong to L1's pool. */
        if (!(r->flags & LEDGER_RF_PERMANENT)) {
            u32 slack = memory_page_overlap(r->first, r->end, slack_first, slack_end);
            c.slack -= slack;
            c.pool -= n - slack;
        }
    }
    c.total = c.fixed + c.slack + c.pool + c.meta + c.bb + c.kdebug + c.other;
    c.phys = in->phys_pages;
    c.diff = (i32)c.total - (i32)c.phys;
    *out = c;
}

void memory_boot_page_counts(u32 kdebug_first, u32 kdebug_pages,
                             struct memory_page_counts *out)
{
    struct memory_page_input in = {0};
    in.regions = ledger_regions;
    in.region_count = ledger_region_count;
    in.allocator_pages = pgalloc_total_pages();
    in.phys_pages = memory_boot_ram_kb() / (PAGE_SIZE / KIB);
    in.low_end = in.phys_pages;
    if (in.low_end > platform_memory_geometry.legacy_end / PAGE_SIZE)
        in.low_end = platform_memory_geometry.legacy_end / PAGE_SIZE;
    in.high_end = boot_high_used;
    in.meta_first = boot_meta_first;
    in.meta_end = boot_meta_end;
    for (u32 i = 0; i < LEDGER_MAX_SURFACES; i++)
        if (ledger_surfaces[i].backing == LEDGER_SB_RAM &&
            ledger_surfaces[i].role == LEDGER_ROLE_CLIENT)
            in.bb_pages += ledger_surfaces[i].npages;
    in.kdebug_first = kdebug_first;
    in.kdebug_pages = kdebug_pages;
    memory_boot_count_pages(&in, out);
}
