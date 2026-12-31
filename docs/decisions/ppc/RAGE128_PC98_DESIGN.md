# Rage 128 のドライバを PC-98 でも使う

> 状態: **現行 (2026-12-29)** — 段 rage-build (ビルドだけ) の設計。PC-98 での動作は未確認で、このままではカードは映らない (§3)。段の状態は票 TASK_PPC_ALIGN_X86 が持つ。
> 出所: fable の起草、PM の確定。逆向きは [GEFORCE_PPC_DESIGN](GEFORCE_PPC_DESIGN.md)。

印: 【確】= コードか試しの実物で確かめた。【推】= 推測 (実物と違ったら止めて報告)。
**段 rage-build の結果は「ビルドだけ」。PC-98 で Rage 128 が映る事は、この段でも次の段でも言えない (§3 の冷えた初期化が未決)。**

## 0. 範囲と段の名前

- 決まり: ドライバ 1 本、機種の #if なし、検査・変異を足さない、PowerMac の動作を変えない、PC-98 では配らない・読み込まない・触らない・gfxmode に出さない。
- 段: **rage-build** (この文書) → **rage-obs** (実機で観測だけ) → **rage-cold** (ドライバの「OF が出した画面を引き継ぐ」前提を外す) → **rage-attach** (PC-98 の繋ぎ) → **rage-98** (実機の受入)。
- GeForce の時との違い【確】: Rage 128 の部品は機種の関数を直接呼ばない。機種の物は全部 `struct rage128_context` (rage128_module.h) で渡る。だから口のヘッダ (platform_gf.h に当たる物)・import の def の on の行・生成器の直しは**要らない**。

## 1. 実物の確認

### 1a. 試しのビルド【確】

| 試した事 | 結果 |
|---|---|
| modules.mk の `MOD_rage128_ON` に pc98 を足すだけで `make build/out/rage128.mod` | 22 本 + 生成物が全部通り、リンクも mkmod も通る。未解決 0。`KMOD reloc=710 imports=26 exports=1 payload=40552 mem=61440`、ファイル 44,648 バイト |
| 上のまま kernel.bin | 823,936 バイト (木の build/out と同じ大きさ)。`rage128_kexports.o` は map で番地 0 = 捨てられている |
| 常駐 rage128_module.c と STUB の rage128_port.c を build/platform/pc98.mk の `C_PLATFORM` に足す | コンパイルは通る。kernel.bin は 823,936 のまま (2 本とも map で番地 0)。R1 の kernel.bin と r1/rage128.mod も組める (R1 でも 2 本は番地 0) |
| 証拠のリンク (`--undefined=rage128_module_load --undefined=pc98_rage128_load`、別名の出力) | 未解決 0。**import の 26 記号は全部 PC-98 のカーネルにある。** kernel.bin 相当は 824,992 (+1,056)、bss +3,040 |
| `make all` 全体、登録検査 | **回していない** (build_sources は写しに .git が無く起動できなかった) |

### 1b. 部品が借りる物 — PC-98 に無い物・意味の違う物

| 物 | PowerMac の実物 | PC-98 | 判定 |
|---|---|---|---|
| import の 26 記号 (tools/prototypes/rage128_imports.def) | 全部 共通の層 (irq・gfx2・kmalloc・kstring・idle_work・palette・reboot・gfx_monitor) | 全部ある【確: 証拠のリンク】 | def は触らない |
| `irq_register` の番号 | `pm_irq_pci` → MPIC の線 (rage128_boot.c) | PIC の IRQ (config 0x3C)。線は共有になり得る。r128_irq.c は自分の要因でなければ IRQ_NONE | 意味が違う。繋ぎの側で吸う |
| `idle_wait_step` | 1 kHz の DEC で起きる (RAGE128_DRV_DESIGN §2 の 7) | `_idle()` = 次の割り込みまで (sys/kern/idle_work.c)。tick は 100 Hz | 待ちの刻みが粗い (最大 10 ms)。上限は時計で見ているので正しさは同じ【推】、速さは rage-98 で測る |
| 時計 `ctx->now_us` | `platform_clock_read_us` (rage128_boot.c) | 同名はあるが **IF=0 で呼ぶ約束** (sys/platform/pc98/clock_source.c)。`sys_time_now` (sys/include/sys.h) を使う | 意味が違う。繋ぎの側 |
| 窓の写像 | 決め打ちの VA 3 つ `PM_RAGE_REG_VA`・`_WINDOW_VA`・`_CURSOR_VA` (platform_ppc_memmap.h、rage128_boot.c) | 無い。PC-98 の PCI の装置は恒等 `paging_map_phys(base, base, …, PAGE_RW｜PTE_PCD)` (geforce_platform.c) | 無い物。繋ぎの側 (VA の定数は足さない) |
| 輪と GART の表 | `pgalloc_alloc_n_owner(…, 25, 0, 0x1000, BOTTOM_UP)` + `P2V` (rage128_boot.c) | 同じ関数がある (sys/kern/mm/pgalloc.h)。PCI のバスマスタなので [HW2] の 64 KB は掛からない【推】 | 同じ形で書ける |
| 掃き `ctx->dma_sync` | `arch_dma_flush` は外の関数 (sys/arch/ppc/arch_cpu.h) | static inline の空 (sys/arch/x86/arch_cpu.h)。番地は取れる | 同じ行で書ける |
| config・bus master | `pm_pci_access` (rage128_boot.c) | `pci_cfg_read32` ほか (sys/include/pci_contract.h、sys/dev/pci/pci.h) | 無い物。繋ぎの側 |
| 装置の ID | 0x1002:0x5046 だけ (pci_capture.h、rage128_boot.c)。BAR0 は 64 MiB ちょうど | PCI の板は別の ID【推】。部品の中に ID の比べは無い【確】 | カードが決まってから (§5-2) |
| 画面の元 `of_width`・`of_height`・`clut`・`output_match`・`edid`・`ref_khz` | OF の画面と OF の木 (rage128_boot.c) | **無い**。これが無いと `rage128_module_init` は 1 を返す (rage128_body.c) | §3。部品の直しが要る |
| `pm_scan_view`・`pm_rage128_window` (rage128_module.h) | display_provider.c・console_text.c が使う | 部品は import していない【確】。宣言だけ | 触らない |
| 失敗した時 (rage128_boot.c、display_provider.c) | `GFX` が auto・指定なし・rage128 の時に試し、失敗したらその起動は of_fb。設定は書き換えない (戻すには `gfxmode of_fb`) | PC-98 に of_fb は無い。同じ役目は `pc98`【推】 | 繋ぎの側 |
| gfxmode の名前 | platform_bootgfx.h に "rage128" | PC-98 の表に無いので `gfxmode rage128` は usage (userland/shell/cmd_sys.c)【確】 | 触らない |
| 配る一覧 | build/core.yaml `machines: [powermac]` | 製品の荷物には入らない【確: core.yaml、packages.yaml に行なし】。tools/pc98_in2_image.py (試験の像) は `KERNEL_PAIRED_MODULES` を全部写すので rage128.mod も入る | §5-3 |

## 2. 段 rage-build の変更

| ファイル | 直し | 行 |
|---|---|---|
| sys/conf/modules.mk | `MOD_rage128_ON := pc98 powermac`。`MOD_rage128_SHIP := powermac` (GeForce と同じ印) | 2 |
| build/platform/pc98.mk | `C_PLATFORM += sys/dev/video/rage128/rage128_module.c sys/platform/pc98/rage128_port.c` | 1 |
| sys/platform/pc98/rage128_port.c (新) | 下の STUB 4 本と、PowerMac と同じ形の `static struct rage128_context ctx = {.now_us = now_us, .udelay = udelay, .bus_master = bus_master}` | 約 30 |
| build/sources/ownership.mk | `gfx_backend_rage128` の行に pc98。新しい本の持ち主の行 (要るかは build_sources の答えで決める【推】) | 1〜3 |
| r128 の 4 本 (下の印) | 注記 1 行ずつ。中身は変えない | 4 |
| docs/tasks/ppc/TASK_PPC_ALIGN_X86.md、docs/decisions/ppc/RAGE128_DRV_DESIGN.md | 「PC-98 はビルドだけ、動作は未確認」と段の表 | 約 10 |
| 計 | **約 50 行 / 9 ファイル** (新 1) | |

- 触らない: rage128_imports.def、生成器、build/module.mk、rage128_module.h (contracts の 1 本。1 行足すと両機種の部品の値が変わる)、rage128_boot.c、core.yaml、gfx_selector.c、platform_bootgfx.h。
- `MOD_rage128_RESIDENT` はそのまま。PC-98 では rage128_boot.c の行は依存の規則になるだけで、組まれない【確】。
- `MOD_rage128_NEED := EXEC` は PC-98 で 1【確: 試しで部品が組めた】。

### 置く関数 (全部 sys/platform/pc98/rage128_port.c、`/* STUB(rage-attach): <する事> */`)

| 関数 | 呼び手 | 今の戻り | 書く段 |
|---|---|---|---|
| `int pc98_rage128_load(void)` | rage-attach: sys/platform/pc98/gfx_selector.c の表の行の `.load` (行はその段で置く) | -1。PCI も装置も読まない・書かない | rage-attach |
| `static u32 now_us(void)` | 今ある: `ctx.now_us` (部品の r128_clock.c ほか) | 0 | rage-attach (`sys_time_now`) |
| `static void udelay(u32 us)` | 今ある: `ctx.udelay` | 何もしない | rage-attach |
| `static int bus_master(int on)` | 今ある: `ctx.bus_master` (部品の r128_send_ring.c) | `OS32_ERR_IO` | rage-attach |

- PC-98 では `pc98_rage128_load` を呼ぶ者が無いので、4 本とも部品に渡らない (読み込まない・触らないの根拠)。
- 完了条件: `git grep -n 'STUB(rage-' -- sys` が STUB(rage-attach) 4 + STUB(rage-cold) 4 と一致。

### 今ある関数に付ける印 (`/* STUB(rage-cold): … */`、注記だけ)

| 関数 | ファイル | 後でする事 |
|---|---|---|
| `rage128_module_init` | rage128_body.c | 「OF の画面が無ければ断る」を、冷えた道では通す |
| `r128_mode_build` | r128_mode.c | 今の行 (`current` = OF の行) が無い時の始め方。pitch と上限を `of_width` から切り離す |
| `check` | r128_snapshot.c | rd・XCLK・メモリの種類を「ファームウェアが書いたレジスタ」以外 (ROM の表か既定値) からも取る |
| `init` | r128_v1.c | 選んだ行 = 今の行だと `r128_mode_switch` が何も書かない (r128_mode.c)。冷えた道では必ず書く |

### 完了条件と回す検査 (今ある物だけ)

1. 両機種の `make all` (PowerMac は全構成)。x86 の `rage128.mod` ができる。
2. PC-98 の kernel.bin の大きさが前と同じ (823,936。変わったら量と理由を報告)。
3. 証拠のリンクを 1 回 (§1a の形、製品の旗に入れない): 未解決 0 と増分を記録。
4. build_sources・include_layers・link_layers・c_dialect・collection_contract の表・ppc_install_media (`HD_SHIPPED` に rage128 が残る事)。
5. PowerMac の rage128.mod は注記 4 行だけの差。**前後のバイト比べはしない**。

## 3. 後の段

| 段 | 中身 | 行 / ファイル |
|---|---|---|
| rage-obs | HW-BASIC の台本で、PC-98 に挿した冷えたカードのレジスタを読むだけ: config の ID・BAR・ROM の BAR、CONFIG_MEMSIZE (00f8)・MEM_CNTL (0140)・PLL の 3・7・10・13・CRTC_GEN_CNTL、ROM の頭 (55 AA) と PLL の表。書かない | 台本 約 60 / 1。ドライバは 0 |
| rage-cold | 印 4 を消す。ctx に「引き継ぐ画面なし」と PLL の値 (rd・XCLK) の欄を足す (`RAGE128_MODULE_OPS_VERSION` を上げる。両機種の部品の値が変わる)。**メモリの制御器と XCLK の PLL の初期化は §5-1 の決定の後** | 部品 80〜150 / 約 6 (初期化を除く) |
| rage-attach | STUB 4 を埋める (`now_us` は描画の待ち時間を測るために要る。PCI を探す・恒等で写す 16 KiB + 8 MiB + カーソル 1 頁・輪 25 頁・IRQ・`RAGE128_STEP`・失敗した時に内蔵の画面で起動する道)。gfx_selector.c の行、platform_bootgfx.h の名前、core.yaml の machines、`MOD_rage128_SHIP` に pc98、ownership。PowerMac と同じ並びの所 (輪・step・load) を rage128_module.c に寄せるかはこの段で決める | 約 200 / 約 7 |
| rage-98 | Ra266 の実機で受入 (gfxmode rage128 → 再起動 → GUI、step 1〜4、失敗した時の起動と `gfxmode pc98` での復旧)。NP21/W に Rage 128 は無い【推】ので、エミュレータの受入は無い | — |

### Rage 128 の BIOS の初期化に頼る所が PC-98 で成り立つか

- 【確】今のドライバは「ファームウェアが出した 8 bit の画面を引き継ぐ」作り。自分で書かず、読むだけの物: PLL の基準分周 rd (PLL 3)・XCLK (PLL 10・13)・メモリの種類 (MEM_CNTL の下位 2 bit) (r128_snapshot.c)、VRAM の量 CONFIG_MEMSIZE (rage128_boot.c、r128_2d.c)、画面の大きさと色の表 (rage128_body.c)。モードの切替えが書くのは CRTC・DDA・画素の PLL だけ (r128_mode.c、r128_clock.c)。メモリの制御器・XCLK の PLL・リセットの後の立ち上げを書く所は無い。
- 【確】木にある手本の写し (docs/decisions/ppc/rage128/) も同じ: X.Org の r128_driver.c は PLL の値を ROM の表から読み (:468-475、:630-634)、ROM が無ければ既定値 2950・65・10300 を使い (:611-622)、MEM_CNTL は読むだけ (:906)。カードの立ち上げは int10 (ROM の x86 のコードを動かす) に任せる (:1057-1064)。NetBSD の r128fb.c に冷えた初期化は無い。**冷えたカードを立ち上げる手順は、今ある BSD/MIT の手本に無い。**
- 【確】PC-98 には OF の画面と色の表 (`clut`) が無いので、`rage128_module_init` は始めの判定で 1 を返して断る。それを満たしても、rd が 0 のまま (PLL が未設定) なら `r128_snapshot` は `clock not usable` で `r128_rd` = 0、`r128_clock` は 0 を返し (r128_clock.c)、行が 1 つもできず やはり 1 を返す。つまり今のままなら壊さずに断る。
- 【推】PC-98 の本体 BIOS は PC/AT の VGA BIOS を動かさないので、電源を入れた後のカードはリセットの値のまま。その状態で MMIO が読めるか・VRAM が使えるかは資料で確かめていない → rage-obs で観測する。
- 【推】ROM の表を読むだけなら、ROM の BAR (config 0x30) を写して読めば ROM のコードを動かさずに済む (X.Org の :428 と同じ)。rd・XCLK はこれで足りる。メモリの制御器は足りない。
- 結論: **PC-98 では成り立たない。** 立ち上げの方法 (§5-1) が決まるまで、rage-cold の後半と rage-attach の受入は見積もれない。

## 4. 大きさ【確: 試しの実物】

| 物 | 値 | 上限 (tools/module_schema.py) |
|---|---|---|
| rage128.mod (x86) | 44,648 バイト、メモリ上 61,440、再配置 710 | 262,144 / 393,216 / 8,192 |
| rage128.mod (PowerPC、木の build/out) | 76,420 バイト | 同上 |
| PC-98 の kernel.bin (製品) | 823,936 → 823,936 (**増えない**) | vmkernel.lz4 の残り 141,697 のまま |
| 証拠のリンク (常駐を残した時) | +1,056 バイト (text +160、data +896)、bss +3,040 | rage-attach で増える量の下限。繋ぎの本体は別に約 1.5〜2.5 KiB【推】 |

- 増えない理由: PC-98 のカーネルは `--gc-sections` で、誰も指さない .o の節は丸ごと捨てられる (map で番地 0)。`-ffunction-sections` は無いので、rage128_port.c に呼ばれる関数を 1 つでも足すとその本の全部が入る。

## 5. 未決 (ユーザーの判断が要る物)

PC-98 に挿す PCI 版の Rage 128 は無い (2026-12-29)。ビルドまでで区切り、続きの段はカードが手に入ってから始める。

1. **冷えた Rage 128 の立ち上げ方。** (a) rage-obs で観測してから決める、(b) ROM の x86 のコードを v86 で動かす (PC/AT のポートを使う所の扱いが要る)。推奨: (a) を先に。メーカーのレジスタ資料から手で書く道は、使わないと決めてある (U162)。手で書く時の手本は、公開の BSD/MIT の実装だけにする。
2. **PC-98 で使うカード (型番・PCI の ID・VRAM の量)。** 今のコードは 0x5046 (PowerMac の AGP の板)・BAR0 64 MiB の決め打ち。推奨: カードが決まるまで rage-attach に入らない (GeForce の gf-g4 と同じ)。
3. **tools/pc98_in2_image.py が試験の像に rage128.mod を写す事。** 試験専用の `deploy-kernel-r1` も同じく全部を写す。読み込む道は無いので害は無い。推奨: そのまま (直すなら「配る部品」の一覧を PC-98 でも引く 3 行。この段には入れない)。

足したくなったが足していない物 (1 行ずつ): `pm_scan_view`・`pm_rage128_window` を機種に依らない名前に替える / rage128_boot.c と PC-98 の繋ぎの同じ並び (輪・step・load) を共通の関数に寄せる / 冷えた初期化の関数 `r128_post` の STUB (方法が未決なので置かない) / PC-98 の内蔵の画面とカードの出力の切替え (GeForce の pc98_route を使うかは未確認)。
