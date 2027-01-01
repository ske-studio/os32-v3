# PowerMac で 16 MiB を超える RAM を使う (N9)

> 状態: **確定 (2026-12-24)** — fable 起草、Opus と sol のレビュー、Opus の第 2 回で確定。実装は 3 段 (§6)。票 TASK_PPC_ALIGN_X86 の N9。
> 出所: PM の作業場の DESIGN.r2 と確定の追記。末尾の「確定」の節が本文より優先。

## 1. 実物の確認
### 1-1. 16 MiB で切っている所 (全部)
| # | 所 | 中身 | 理由 (コードの注記) |
|---|---|---|---|
| a | sys/platform/powermac/kboot_reserve.c | `PM_ADMITTED_END 0x01000000`、`info->admitted_end` に固定で入れる | :1-5「design's fixed window だけを認める」。[1,15) MiB が available で覆われる事だけ証明  |
| b | 同 :9, 51, 77 | `PM_WINDOW_END 0x00f00000` — 低位は [1,15) MiB、[15,16) は捨てる | platform_memory_desc.h 「B2 proves [1,15)MiB; discard [15,16)MiB」 |
| c | 同 :11-12, 81-92 | HPT 128 KiB を available の [16,32) MiB から先頭一致で取る | 「HPT は管理 RAM の外」(desc.h)。今は 16 MiB より上が RAM でないので外に在る |
| d | platform_memory_desc.h | geometry = {15M, 15M, 16M, 16M, **ram_ceiling=16M**} | high_first = ram_ceiling なので共通の高位の道が 0 ページになる |
| e | sys/platform/powermac/memory.c | `admitted_end == ram_ceiling == 16M` の照合、`platform_memory_probe_high()` は常に 0 | :6-9「reg・available のどちらの写しも、ここでは割り当てのページを増やさない」 |
| f | sys/platform/powermac/kernel_boot.c | `PPC_BOOT_MEM_KB 16384`、detect の結果が 16384 でなければ `ppc_stop()`、`paging_init(16384)` | 起動の恒等を 16 MiB に固定 |
| g | sys/platform/powermac/ppc_kernel.c、pci_boot_memory.inc | `KBOOT_MEM_KB 16384` → `memory_boot_init`・`sys_mem_kb` | `mem` の「Physical : 16384 KB」の出所 |
| h | kernel_boot.c | 起動の表の検査: HPT の範囲と [15,16) MiB が**写っていない**事 | HPT を恒等に入れない約束 |
| i | pci_boot_memory.inc | GEM の池 ≤ `MEM_PHYS_WORKSPACE_FLOOR`、≤ `PM_USB_DMA_WINDOW` (16 MiB) | 装置の池は低位 (§4)。**変えない** |
| j | (1224o) ppc_kernel.c、display_provider.c、sys/dev/video/of_fb/backend_of_fb.c、of_fb_draw.c | 端末のヒープ 1 MiB・画面の影・退避・描画の面を [5 MiB, `pgalloc_arena_end()`) から取る | 低位のアリーナの上端。高位を足しても増えない (R1) |
共通の mm (sys/kern/mm) には 16 MiB の決め打ちは無い。共通の GUI の面 (sys/hal/gfx の 4 か所) も低位のアリーナで頭打ち (§8)。

### 1-2. PC-98 はどうしているか
- 低位 [0,15) MiB はローダの申告 (`legacy_end` で頭打ち、memory_boot.c)。[15,16) MiB は system space として RESERVED 。
- 16 MiB より上: `platform_memory_probe_high()` (pc98/memory.c) が BIOS の 0594h を読み、1 MiB ごとに書いて確かめた連続分の末尾 PFN を返す → `memory_boot_detect` (memory_boot.c) → `memory_boot_add_high`  が [16M, high_end) を RAM に、[ram_ceiling=2 GiB, 4 GiB) を MMIO に。
- 上限は 2 つ: `MEM_PHYS_RAM_CEILING` 2 GiB (memmap.h、D11) と、**表が低位の [12,15) MiB (768 頁) に入る量** (`memory_boot_high_fit`、:91-100)。
- 恒等の写し: `paging_init` が min(検出, 32 MiB) (paging_boot.inc)、その上は `pgalloc_stage_online` (pgalloc.c) が RAM の区間だけ `paging_map_phys` で張り、PT は workspace から取る。
- 表 (docs/02_memory.md): bitmap 2 面 + owner・pin 各 1 B/PFN = 2.25 B/PFN (`PGALLOC_META_BYTES`、pgalloc.h)、workspace = 1 + GF 70 + (32 MiB より上の PT の数) 頁 (memory_boot.c)。

### 1-3. PowerPC の MMU の今 (案 D)
- カーネルは **RAM の BAT を持たない** (sys/arch/ppc/kernel_cpu.c、:33-58 で全部無効)。写しは x86 の形のソフトの PD/PT (共通の paging.c)、HPT は**その写しの控え** (DSI/ISI の miss で `ppc_hpt_spill` → `ppc_pd_lookup` → `hpt_insert`、kernel_hpt.c、pd_walk.c)。
- HPT は 128 KiB 固定 (kernel_hpt.c、HTABMASK=1): 2,048 PTEG × 8 = 16,384 PTE = **同時に 64 MiB 分**。満杯は 16 枠の巡回で追い出す 。根の切替 (`ppc_root_load`、kernel_mmu.S) のたびに全部 0 にする。
- miss の処理は実番地で動き、PD/PT を物理番地で読む (pd_walk.c)。高い番地の PT・ページでも読める。
- P2V/V2P は恒等 (platform_ppc_memmap.h)。7400/7450 の違いは TLB の消し方 (dssall、kernel_mmu.S・kernel_hpt.c) と BAT の本数だけで、**RAM の量には関わらない**。

### 1-4. 食い違い
| 項目 | PC-98 | PowerMac の今 | 物理の理由があるか |
|---|---|---|---|
| 16 MiB より上の RAM | 確かめた分を全部 (上の 2 つの上限まで) | 使わない | **無い** → 揃える (N9) |
| RAM の量の出所 | BIOS 0594h + 書いて確かめる | OF の /memory の reg・available (kboot_capture.c、空の DIMM は :105 で飛ばす、隣り合う区間は :113-121 で 1 つに) | 有る (ファームウェア)。書いて確かめる事はしない |
| 高位の中の使えない所 | 無い (連続) | HPT・OF が握った所 (QEMU の実測で [64,72) MiB と末尾) | 有る → 「高位の穴」の口を 1 つ足す (§3) |
| [15,16) MiB | system space (装置が居る) | 捨てている (装置は居ない) | 無いが U107 で**同じ形のまま** (1 MiB の損) |
| `mem` の説明 | V86 の窓・VRAM・system space | 同じ文が出る (PowerMac には無い) | 有る → §5 |


## 2. 案の比較と推奨
| 案 | 中身 | 届く RAM | 常駐の増え (1.5 GiB) | 評価 |
|---|---|---|---|---|
| **A (推奨・PM 決定)** | PC-98 と同じ上限の決まり。ram_ceiling を 2 GiB に、probe_high が OF の値を返す、穴を RESERVED に。BAT 無し・HPT 128 KiB のまま | 2 GiB 未満かつ表が入る量 (4 MiB 刻みで最大 1,804 MiB)。G4 の 1.5 GiB は全部 | 表 663 頁 = 2.6 MiB (RAM から。像は +約 1 KiB) | 共通の道をそのまま通る。新しい仕組みは「穴」の口だけ |
| C | BSD の形: RAM を DBAT で恒等に、HTAB を RAM に合わせて 16 MiB | 7400 は BAT 4 本 = 1 GiB | HTAB 16 MiB | 却下: 案 D に反する。BAT は PTE より先に効き、見張りの頁と「HPT を写さない」約束が崩れる。根の切替ごとの全消去が重い |
表の量 (式は 1-2、`limit` = 使う RAM の末尾 PFN): 64 MiB 88 頁 / 128 MiB 113 頁 (452 KiB) / 512 MiB 263 頁 (1.03 MiB) / 1.5 GiB 216+447 = **663 頁 (2.59 MiB)**、[12,15) MiB の 768 頁に入る (残り 105)。今は 4 頁。
段 0 の実測 (QEMU mac99 7400): reg は [0, RAM)、HPT は 0x01000000。高位の available は [16,64) MiB、[72 MiB, 末尾−約 3.7 MiB)、末尾の手前 0.94 MiB の 3 つ → **穴は HPT・[64,72) MiB (load-base)・末尾の手前 1.72 MiB の 3 つ**、末尾の 1 MiB は切り落とし。手で計算した期待 (正は §7 の host の道具):
| -m | Physical (reg の上端) | 使う RAM の末尾 | 高位で使う量 | RAM (低位 15,360 KB を足す) |
|---|---|---|---|---|
| 128 | 131,072 KB | 133,169,152 B = 130,048 KB | 103,584 KB | 118,944 KB |
| 512 | 524,288 KB | 535,822,336 B = 523,264 KB | 496,800 KB | 512,160 KB |
| 1536 | 1,572,864 KB | 1,609,564,160 B = 1,571,840 KB | 1,545,376 KB | 1,560,736 KB |
- カーネルが直に見える範囲: 登録した RAM 全部が恒等 (VA = PA < 2 GiB)。アプリの帯 0x80000000〜・lease・装置の窓と重ならない。PowerMac の PCI は 0x80000000 以上で、2 GiB の上限は物理とも合う。
- HPT は **128 KiB のまま** (BSD の式 — NetBSD 36eddebc sys/arch/powerpc/oea/pmap.c:3325-3333、FreeBSD b907757 sys/powerpc/aim/mmu_oea.c:826-836 — は 1.5 GiB で 16 MiB だが、あちらは HTAB が写しの本体)。64 MiB 分は総容量で、同じ組に集まればそれ未満でも追い出しが起きる (sol)。それでも miss が増えるだけ。
- GF の PT 70 頁 (R8): 共通の式が「高位 RAM の有る機械」に一律で足す予約 (memory_boot.c)。PowerMac に GeForce は無いが、式を機種で分けると PC-98 の配置が変わるので N9 では触らない (280 KiB、1.5 GiB でも入る)。
- 1 MiB の枠: 表は起動の後に RAM から取る。像に入るのはコード約 +1 KiB と穴の表 136 B (BSS)。第 1 段のローダは触らない。root は shell の文言 +約 0.3 KiB。

## 3. 部品の境目
### 3-1. 使う RAM の規則 (kboot_reserve.c、OF を切る前。規則はこの 1 つ)
**使う RAM = (reg ∩ available を頁へ内向きに丸めた区間の [16 MiB, 2 GiB) の部分) − HPT。それ以外は取り返さない (必須。OF が動かした OHCI は memory_boot_init の後まで止まらない — usb_boot.c の引き継ぎは platform_boot_services)。**
```c
/* kboot_info.h */
#define PM_HIGH_HOLES 16
struct pm_kboot_info { /* ...今の欄... */
    u32 high_end;                           /* バイト、頁整列。最後の使う区間の末尾。0 = 高位なし */
    u32 hole_count;
    struct pm_region hole[PM_HIGH_HOLES];   /* 昇順・重なりなし・[16 MiB, high_end) の中。hole[0] は必ず HPT を含む */
};
/* kboot_reserve.c: HPT を決めた後 (今の :93 の後) */
static void high_plan(struct pm_kboot_info *info, u32 hpt)
{
    u32 pos = PM_ADMITTED_END, end = PM_ADMITTED_END;   /* pos: ここまで決めた、end: 最後の使う区間の末尾 */
    unsigned i = 0, j = 0;                               /* i: reg、j: available。どちらも昇順 (capture が並べる) */
    info->hole_count = 0;
    hole_add(info, hpt, hpt + PM_HPT_BYTES);             /* 先に 1 枠。以後の hole_add は重なり・隣を併合 */
    while (i < info->ram.count && j < info->available.count) {
        const struct pm_region *r = &info->ram.v[i], *v = &info->available.v[j];
        u32 a = max3(r->start, v->start, pos), b = min3(r->start + r->size, v->start + v->size, PM_HIGH_LIMIT);
        a = (a + 0xfffU) & ~0xfffU;  b &= ~0xfffU;       /* 内向き */
        if (a < b) {                                     /* 交わり 1 つ */
            if (a > pos && !hole_add(info, pos, a)) break;   /* 満杯 → 手前で切る */
            pos = end = b;
        }
        if (r->start + r->size < v->start + v->size) i++; else j++;
    }
    info->high_end = end > PM_ADMITTED_END ? end : 0;    /* 末尾の使えない所は切り落とし */
    /* high_end より上に残った穴 (HPT も) は表から落とす。HPT が範囲の外なら今の位置・整列の検査だけ */
}
```
- `PM_HIGH_LIMIT` = `MEM_PHYS_RAM_CEILING`。HPT の場所は今のまま ([16,32) MiB の available の先頭。[15,16) MiB へは移さない)。
- 低位 [1,15) MiB の証明  と `info->admitted_end` (16 MiB、低位の診断用) は変えない。
- 表示: 引き継ぎの前に `KB HIGH end=%08x holes=%u` と穴ごとに 1 行 (今の `KB` 行とは別の行)。G4 の地図は物理 CD のカーネルの `[boot] of-range` (ppc_kernel.c、全区間) で採る。
- 手本: reg と available を分け、空きは available から — NetBSD 36eddebc sys/arch/powerpc/powerpc/ofw_machdep.c:217, 266, 518 と oea/pmap.c:3175-3320、OpenBSD 6eae951 sys/arch/macppc/macppc/ofw_machdep.c:144-153、FreeBSD b907757 aim/mmu_oea.c:732。IEEE 1275 PowerPC binding 2.1。

### 3-2. 共通の口 (sys/include/platform_memory.h に宣言 1 つ、定義は両機種の memory.c)
```c
/* i 番目の「高位の中で RAM にしない区間」(PFN、半開、昇順)。無ければ 0。paging の前、IF=0。 */
int platform_memory_high_hole(u32 i, struct platform_memory_span *out);
```
- 段 1: pc98/memory.c と powermac/memory.c の両方が `return 0;` (static inline にしない)。段 2 で PowerMac だけ `hole[i]` を PFN で返す。
- PowerMac の `probe_high()` は `ppc_boot_info()->high_end / PAGE_SIZE` (書いて確かめない)。geometry は `{15M, 15M, 16M, 16M, MEM_PHYS_RAM_CEILING}`。
- `pm_memory_validate`: `admitted_end == high_first`、`high_end == 0 || (16M < high_end <= ram_ceiling、頁整列)`、穴が昇順・重なりなし・範囲の中、HPT が `high_end` より下なら全体が穴の 1 つに含まれる (「一致」は求めない)。

### 3-3. pgalloc への渡し方 (memory_boot.c)
```c
static u32 boot_high_used, boot_hole_pages;        /* 登録した高位の末尾 PFN、その中の穴の頁 */
static u32 memory_boot_high_trim(u32 high_end)     /* high_fit が穴の中で切ったら手前の RAM の末尾へ */
{
    struct platform_memory_span h; u32 i, again;
    do for (again = i = 0; platform_memory_high_hole(i, &h); i++)
        if (h.first < high_end && high_end <= h.end) { high_end = h.first; again = 1; }
    while (again);
    return high_end > platform_memory_geometry.high_first / PAGE_SIZE ? high_end : 0;
}
/* memory_boot_init :261-262 */  high_end = memory_boot_high_trim(memory_boot_high_fit(high_end, top));
/* memory_boot_add_high: 今の 3 つの呼び出しの後 */
for (u32 i = 0; platform_memory_high_hole(i, &h) && h.first < high_end; i++) {
    if (!physmem_exclude(&boot_memory, h.first, h.end, PHYSMEM_RESERVED)) return 0;   /* trim の後なので h.end <= high_end */
    boot_hole_pages += h.end - h.first;
}
u32 memory_boot_high_end(void) { return boot_high_used; }   /* 新: 登録した末尾 PFN (0 = 高位なし) */
```
- 表の大きさ・穴・登録量は**全部この `high_end` 1 つ**から計算する。`memory_boot_sum_kb` は穴を引く。`memory_boot_page_counts`  の `in.high_end` は逆算をやめて `boot_high_used` を使う (PC-98 は穴が無いので同じ値)。
- 末尾 PFN = 最後の RAM の末尾 (pgalloc.c の `limit` と一致する)。`physmem` の重ねは種類の大きい方が勝つので RAM を足した後に抜いてよい。穴は台帳の区間に載せない。
- 写し: `pgalloc_stage_online` は RAM の区間だけ張るので、穴 (HPT も) は写らない。

### 3-4. 起動の順 (PowerMac、PTE/HPT・BAT)
```c
/* kernel_boot.c */ (void)memory_boot_detect(PPC_BOOT_MEM_KB);  paging_init(PPC_BOOT_MEM_KB);  /* 起動の恒等は 16 MiB のまま */
/* pci_boot_memory.inc の後 */
for (u32 p = info->hpt_pa / PAGE_SIZE; p < (info->hpt_pa + info->hpt_bytes) / PAGE_SIZE; p++)
    if (pgalloc_audit_ram(p)) kboot_stop("hpt_in_ram");              /* HPT が使う RAM と交わらない */
/* ppc_kernel.c */ const struct pm_region *last = &info->ram.v[info->ram.count - 1];
sys_mem_kb = (last->start + last->size) / KIB;
```
- `paging_init` に 16 MiB を渡し続けるのが要: [16,32) MiB に HPT が在るので、そこは stage_online に張らせる (kernel_boot.c の「HPT が写っていない」検査はそのまま通る)。
- **BAT・SDR1・SR・HPT の大きさは変えない。7400 と 7450 で分ける所は無い** (MPC7450UM 5.4・5.5、PEM 7.6.1 — 節の番号は実装者が手元の版で確かめる)。

### 3-5. PowerMac の画面の面 (R1、段 2)
1-1 j の 4 か所の上端を `pgalloc_limit_pfn()` に (root_image.c と同じ形、TOP_DOWN)。端末のヒープ 256 頁・退避・描画の面 (1920x1200 で各 563 頁)・画面の影が高位へ移る。どれも CPU が P2V で触るだけで、装置には番地を渡さない。共通の 4 か所 (sys/hal/gfx) は触らない (§8)。
## 4. DMA
| 装置 | バッファの出所 | 高い番地が渡るか |
|---|---|---|
| 音 (AWACS) | 固定の池 0x7E0000 から 5 頁 (platform_ppc_memmap.h、snd_boot.c) | 渡らない |
| USB (OHCI・EHCI) | 記述子は固定の池。データは行き先の物理頁へ直、または普通のメモリの窓 ([USB_EHCI_DESIGN](../usb/USB_EHCI_DESIGN.md) §3) | 渡りうる |
| LAN (GEM) | 固定の池 [0x800000, 0x860000) (gmac_dma.c、pci_boot_memory.inc) | 渡らない |
| ATA の HDD (MacIO) | 読み書きは DBDMA (sys/platform/powermac/ide_dma.c)。記述子は DMA の池の 1 頁、データは起動の時に上から取る連続 16 頁の中継 (呼び手との間は CPU が写す)。窓や領域が取れない時と Kauai は PIO | 渡りうる (中継) |
| ATAPI | READ(10) は DBDMA 対応 | 高位の頁へも直接渡りうる。4 B 非整列や頁を引けない場合は中継 |
- 装置に渡す番地は、上の表の USB のデータ、ATAPI の読み先、HDD と ATAPI の中継を除いて固定の池だけ。ほかの `pgalloc_alloc_phys` の頁 (高位に成りうる) は装置に渡さない (soft_opna・fm_adpcm・pcm86 は CPU だけが触る)。
- キャッシュ: `ppc_dma_sync` (sys/arch/ppc/dma_cache.c) は池の VA の行を dcbst/dcbf/dcbi するだけで、RAM の量に依らない。**今のまま**。HDD の中継は `arch_dma_flush` で掃く。
- UniNorth の DMA の窓 16 MiB (`PM_USB_DMA_WINDOW`、gmac_tree.c) の中に池が在る事の static assert は残す。

- §3-5 の面 (端末のヒープ・影・退避・描画) は高位に成るが、**DMA しない** (画面へは CPU が写す)。

## 5. `mem` の表示 (PC-98 の出力は 1 バイトも変えない。PM 決定)
- 意味: `Physical` = OF の `/memory` の `reg` の最終区間の上端 (`sys_mem_kb`。末尾の OF の予約も含む)、`RAM` = 登録量 (`sys_ram_kb`。穴と [15,16) MiB を除く。台帳の表の頁は含む)。例は §2 の表。
- 文言の出し分け: `MemStat` は 220 B のまま。`flags` の空きに `#define MEMSTAT_LEGACY_LOW 16UL` (os32_kapi_shared.h の次。「低位に V86 の窓・VRAM・ROM と 15-16MB の system space が在る」)。**システムの照会 (app_id 0) の時だけ**、PC-98 の `platform_mem_stat_diag` (pc98/platform_mem_stat.h) が立てる。PowerMac は触らない (R7)。shell は `mem_stat(0)` (cmd_sys.c) を先に呼ぶ。システムの flags は今は画面に出ない  ので PC-98 の文は変わらない。
| 行 (cmd_sys.c) | bit 有り (PC-98、今の文のまま) | bit 無し (PowerMac) |
|---|---|---|
| RAM  | `usable (15-16MB system space excluded)` | `usable (firmware and page-table areas excluded)` |
| :84 | `NULL guard; … V86 窓` | `NULL guard; 00000000-00100000 unused (not mapped)` |
| :86 | `VRAM; … Kernel band` | `Kernel band` だけ |
- [ABI]: スロット・構造体・HWDEV 契約 (hwdev_contract.h) は不変。ただし既存の口の出力の意味が 1 bit 広がるので、v53 (`KAPI_O_EXCL`) と v110 (版上げの漏れを後で直した例) の先例 (KAPI_SPEC.md) に従い **v113 に上げる** (番号は本線に確認済み)。番号の追加だけで据え置いた例  はエラー番号で、ここには当たらないと読んだ。kapi_sysinfo.c の 220 の assert と mem_stat_test.c はそのまま通る。

## 6. 変更の表・段・検査
| ファイル | 変更 | 行 |
|---|---|---|
| sys/include/platform_memory.h、pc98/memory.c、powermac/memory.c | `platform_memory_high_hole` (段 1 は両方 0)、PowerMac の probe_high・validate | +45 −8 |
| sys/kern/mm/memory_boot.c・memory_boot.h | 穴の除外・trim・合計・`memory_boot_high_end` | +34 −5 |
| sys/platform/powermac/kboot_info.h・kboot_reserve.c・platform_memory_desc.h | high_end・hole、`high_plan`・`hole_add`、ram_ceiling | +75 −4 |
| sys/platform/powermac/kernel_boot.c・ppc_kernel.c・pci_boot_memory.inc | mem_kb、`KB HIGH` の行、hpt_in_ram | +16 −3 |
| ppc_kernel.c、display_provider.c、of_fb/backend_of_fb.c、of_fb_draw.c | 上端を `pgalloc_limit_pfn()` に | ±4 |
| sdk/include/os32/os32_kapi_shared.h・sdk/kapi.json・pc98/platform_mem_stat.h・userland/shell/cmd_sys.c | flag 1 bit、v113、文言 | +24 −6 |
| tests/support/ppc_vm.py ・tests/system/ppc_of_loader.py  | `-m` を引数に (既定 128M) | +6 −2 |
| tests (新) | host: 穴と trim / 道具: OF の区間 → 期待の Physical・RAM / 週次: ppc_ram_sizes | +200 |
| docs/02_memory.md・ARCH_COMPAT_CONTRACT.md (AC-MEM-1、§9)・TASK_PPC_ALIGN_X86.md (N9)・KAPI_SPEC.md (§3-2 の表)・DECISIONS | 追従 | +40 |
| 段 | 中身 | 製品の変化 |
|---|---|---|
| 1 穴の口 | §3-2 の宣言と両機種の 0 を返す定義、§3-3、host の検査 | 両機種とも不変 |
| 2 有効化 + 画面の面 | §3-1・3-2・3-4・3-5、ppc_vm の `-m`、ppc_ram_sizes | PowerMac が RAM を全部使う |
| 3 `mem` の表示と受入 | §5 (v113、clean ビルド)、文書、§7 の残り | `mem` が本当の事を言う |
触る既存の検査 (r1 の木で os32-touched-checks、1224o では引き直していない): 直接 = bootcfg・gfx2_r1_retired・input_kbd_diag・irq12_delivery・pc98_loop_mount・ppc_fb_band・ppc_g4_boot・third_party_licenses。週次専用 = b04_boot_lifetime・ext2_format_shell(_more)・hdd_staging・pc98_loop_mount_regress・ppc_ata_guest・ppc_boot_74xx・ppc_boot_750・ppc_boot_clock・ppc_common_compile・ppc_configured_nap・ppc_cpu・ppc_dma_pool・ppc_fd_boot・ppc_hfs_cancel・ppc_netcd(_host)・shell_format。段 3 は kapi_abi・mem_stat_test。of_fb の 2 ファイルの分は実装者が引き直す。
固定の値・差し込み: `-m 128M` 2 か所。stub (tests/support/fixtures/ppc_cpu/trace.c、ppc_g4.c) に `high_hole` が要るかはリンクで確かめる。ppc_cpu の変異の目印 (kernel_boot.c・kboot_detach.h) は ci lint、週次の差し込みは sites.py、新しい検査は collection_contract の表へ。全 6 構成を組んでから返す。

## 7. 受入 (期待の出所 = この設計の節。変異は段ごと 2 本まで)
| 段 | 項目 | 変異 |
|---|---|---|
| 1 | host: 非整列の端・隣り合う穴の併合・reg の境界をまたぐ available・表が満杯・high_fit の端が穴の中、の 5 例で、穴の頁が eligible で無い・合計・頁の勘定の diff=0。穴なしは今と同じ値 | ① exclude を外す ② trim を外す |
| 2 | QEMU mac99 7400・7450 × -m 64・128・512・1536: 起動の `[boot] of-range` を host の道具に通した Physical・RAM と `mem` が一致 (§2 の表は手計算の控え)。`hpt_in_ram` で止まらない。**高い頁の証拠**: 16 MiB 超 (全部) と 256 MiB 超 (512・1536) の頁を取り、書いて読み、返す。穴の頁が写っていない (検査の像の kdebug)。800x600 の GUI が出る | ① HPT を表に入れない → 止まる ② probe_high が 0 → RAM 15 MiB |
| 3 | 起動の記録に `renbunsetsu ready` が出て、連文節の変換が 1 つ通る (-m 128)。40 GB の ext2 で `fsck -n /` が最後まで。`mem` の 3 行が §5 のとおり、PC-98 は NP21/W で前の版と同じ文。旧 220 B の呼び出し (mem_stat_test) | ① PowerMac でも bit を立てる ② `Physical` を 16384 に戻す |
- 実機 G4 (CD-R + HDD 導入の日): 物理 CD の `[boot] of-range` の全区間と `KB HIGH`・穴 (写真 → host の道具で期待値)。`mem`。`fsck -n /` (40 GB)。連文節。**USB の鍵盤を 10 分使い、その間に高位の頁へ書いた模様が壊れない** (R5)。LAN の rshell・reboot。大きいファイルの cp。

## 8. G4 の 1920x1200 の GUI の面は足りるか — **足りない見込み** (計算)
- 低位のアリーナ = [5 MiB, `arena_end`)。1.5 GiB では表 663 頁が [12,15) MiB から引かれ、`arena_end` = 3,177 PFN → 1,897 頁 (7.4 MiB)。固定の池 (音・USB 32 頁、GEM 96 頁) を引いて **1,769 頁**。RAM が多いほど表が増えてここは狭くなる (128 MiB なら 2,319 頁)。
- 1920x1200 の 8 bit の全画面 1 枚 = 563 頁。共通の 4 か所 (sysmem.c の面、layer_head.c、lock.c の staging、gfx_core.c の親の画面) が 1 枚ずつ取ると 2,252 頁で**入らない**。3 枚でも残り 80 頁で、アプリの頁も下から配られる (pgalloc_owner.inc)。800x600 (各 118 頁) は入る。gshell が実際に何枚取るかは読んでいない。
## 未決 (ユーザーの判断、1 件)
1. **G4 の 1920x1200 の GUI。** 推奨: N9 の後に別の票で共通の 4 か所の上端を `pgalloc_limit_pfn()` に (PC-98 の面の配置が変わるので NP21/W と Ra266 の受入が要る)。それまで G4 の GUI は 1024x768 以下 (各 192 頁) で受け入れる。
## 確かめていない事 (V4)
- G4 の Apple OF の available の形と、HPT の [16,32) MiB の空き (導入の日に採る)。OF の DMA が高位へ書くか。
- アプリの `malloc(15.8 MiB)` の道と、PC-98 で 1 GiB を超える表が回った実績 (-m 1536 が初めての可能性)。
- §2 の期待の表は手計算。PEM・MPC7450UM の節の番号は記憶。
## 反論
- 無し。補足 1 つ: KAPI は構造体を伸ばさなくても、先例から版上げは要ると読んだ (§5)。

## 確定 (2026-12-24、Opus の第 2 回「確定してよい」、PM が反映)
- N1 (P2): §5 の PC-98 の bit の条件は `app_id == 0` でなく `!(snap->flags & MEMSTAT_HAS_AS)`。`platform_mem_stat_diag` は `snap.app_id` を入れる前に呼ばれ、app_id を見るとアプリの照会にも立つ (kselftest/appmem.inc の照合が落ちる)。
- N2 (P2): §7 段 1 の host の例は、除外・trim・合計・勘定だけ (試験用の high_hole を差す)。「非整列の端・隣り合う穴の併合・reg の境界・表が満杯」は段 2 の host へ。
- N3 (P3): §8 の共通の面は 5 か所 (sys/hal/gfx の video_snapshot.c も)。親の画面は bb と描画の面で約 1,165 頁の**連続**。低位の最大の塊 (1,033 頁) に入らない。
- N4 (P3): §3-3 に `boot_high_used = high_end;` を足す。`hole_add` は「重なり・隣は併合し、枠を使わない時は満杯でも成功」。
- 未決 1 (G4 の 1920x1200 の GUI) は N9 と別の票。N9 で今より悪くならない事は Opus が確かめた (4 か所が高位へ移り、低位に全画面 2 枚が入る)。
- KAPI v113 はこの段だけで上げる (os32pm 了承 2026-12-24)。実装は大きい PR が main に入った後の main から。
- KAPI v113 は先に main へ入った (2026-12-25)。この段は KAPI を変えない。共通の面 (§8) は [面の段](GFX_HIGH_SURFACE_DESIGN.md) で高い番地へ広げた。
- 既知の制限: G4 の実機での連続の塊の大きさは未確認。高い番地に面を置いた時の速さは測っていない。
