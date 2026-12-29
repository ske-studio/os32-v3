# GeForce のドライバを PowerMac でも使う

> 状態: **現行 (2026-12-29)** — 確定した設計。gf-words は本線が担当する。段 gf-build (ビルドだけ) から始める。PowerMac での動作は未確認。段の状態は票 TASK_PPC_ALIGN_X86 が持つ。
> 出所: fable の起草、sol と Opus のレビュー、PM の決着。

2026-12-29。**前提: PR #97 (部品の import の定義に on を付ける形、int-1229m) と PR #98 が main に入った後。**
この文書はソースを触らずに書いた。ビルド・試験はしていない。r2 への Opus・sol のレビューと PM の決着を全部入れてある。
**段 gf-build の結果は「ビルドだけ、動作は未確認」。** PowerMac で GeForce が動く事は段 gf-g4 まで言えない (QEMU の PowerMac に GeForce は無い)。
印: 【確】= コードか実物で確かめた。【推】= 推測。実物と違ったら止めて報告する。

## 0. 前提と範囲

- ユーザーの決定: GeForce は PCI のカードなので PowerMac でも実装の対象。「実証は後でいいのでビルドが通るところから」。「実際に繋ぐ部分はスタブとして用意しておいて」。Trident と 82557 は対象外。
- 決まり: ドライバは 1 本で写しを作らない。機種の `#if` と装置ごとの警告の印を入れない。登録検査・変異は増やさない。[HW3]・[L1]。
- 段の名前: **gf-build** (この文書) → **gf-words** → **gf-attach** → **gf-g4** (§8)。

## 1. 完了条件

1. 両機種の `make all` が通る (PowerMac は全構成)。PowerPC の `geforce.mod` ができる。
2. PC-98 の入力を変えない: import の def の PC-98 の行の順・番号・値・表、contracts の 15 本、ソースの一覧の並び。**前後の逆アセンブルの比べはしない** (ユーザー 12-26)。PC-98 のオブジェクトが変わってよいのは次の 3 つだけ: gf_wc.c の `serial_puts` → `serial_puts_polled`、geforce_module.c の `PIT_HZ` → `OS32_TICK_HZ`、警告の直し 3 件 (§4f)。
3. PowerMac では geforce.mod を配らない・既定で読み込まない・装置に触らない (§5)。
4. `git grep -n 'STUB(gf-' -- sys` が §3 の一覧と一致する。
5. geforce.mod (PowerPC) の大きさを測って報告する。**524,288 バイト (tools/module_schema.py) を越えたら、上限も旗も触らずに止めて報告する。**

## 2. 今の実物【確】

| 物 | 場所 | 中身 |
|---|---|---|
| 部品の定義 | sys/conf/modules.mk | `ON := pc98`、`NEED := GEFORCE`、156 本、`RESIDENT := geforce_module.c`。`TREE_SRCS` に `sys/platform/pc98/geforce/resources.c` |
| 常駐 (PC-98) | sys/conf/features/geforce.mk、build/geforce-pc98.mk | geforce_module.c・geforce_platform.c・gf_wc.c・gf_production_cfg.c・geforce_dma.c + 起動時の 4 本 (resources.c・gfinit_resources.c・recover_gf_locate.c・pci_locate.c、`-DGF_PRODUCTION`) |
| 機能の関門 | build/select.mk、187-196 | `FEATURE_GEFORCE=1` は x86-pc98 以外でエラー。PowerMac の既定は 0 (build/platform/powermac.mk) |
| import の表 | tools/prototypes/geforce_imports.def | 46 記号、contracts 15 本 |
| 部品の生成器 | tools/gen_sqlite_imports.py | `generate` は `enumerate(doc['imports'])` で番号を振り、`dict(row, …)` を値の計算に入れる。関数 `definition_for` が `*_imports.powermac.def` に差し替える。build/module.mk に同じ wildcard |
| on の意味 | tools/gen_kdebug_imports.py `import_rows` | `r.get('on', platform) == platform` の行だけ残し、その後で番号を振る |
| `.powermac.def` | tools/prototypes/atapi_imports.powermac.def | これ 1 本だけ。8 記号 (kprintf・ide_multiple_reset_bank・ppc_load8・ppc_store8・ppc_sync・pm_ide_window・pm_atapi_bank・cpu_delay_us)。PC-98 の def は 3 記号 (cpu_delay_us・kprintf・ide_multiple_reset_bank) |
| 核のリンク (PowerMac) | build/targets/ppc-powermac.mk | `--gc-sections,--no-undefined`。`KB_KEEP_RESET` は外から足せる旗 |
| 常駐の足し方 (PowerMac) | build/platform/powermac.mk | `C_PLATFORM_EXEC += …` |
| 配る部品の一覧 | ppc-powermac.mk、tests/infra/ppc_install_media.py | `HD_MODULES` も検査も `MOD_BUILT` の全部を求める |
| 警告の旗 | build/config.mk (`KERNEL_CFLAGS … -Wall`)、build/arch/ppc.mk (`-Wextra -Werror`) | PowerPC だけ -Wextra。本ごとの緩めは ppc-powermac.mk (ide.o・console.o の `-Wno-sign-compare`、fep の ime_dict.o の `-Wno-type-limits`、sqlite の s_roundPackToF64.o の `-Wno-unused-label`) |
| モニターの経路 | backend_geforce.c、geforce_body.c、geforce_module.c | `pc98_route_*` 5 関数 + 弱い `pc98_route_safe` |
| PowerMac の核に無い物 | sys/conf/features/kdebug.mk、build/sources/common.mk、gf_wc.c、geforce_module.c、geforce_platform.c | `debug_probe_register/unregister` (debug_probe.c が pc98 だけ)、`gfx_monitor_declared` (monitor.c が PENDING の組)、`serial_puts`、`PIT_HZ` (tools/ppc/kboot_audit.py が落とす)、`recover_gf_dev`・`recover_gf_second` |
| PowerPC で外の関数になる物 | gf_mpeg.c、sys/arch/ppc/arch_cpu.h | `arch_dma_flush` (x86 は inline) |

PowerPC のコンパイラにそのまま掛けた結果 (構文の確認だけ): 部品 155 本中 138 本が通る。落ちるのは `pc98_route.h` の 1 本と -Wextra の 16 本 (使わない引数 11、初期化の欄 5)。

## 3. 新しい関数の一覧 (U163)

作らない口: 割り込み (GeForce は見回り、U172)。レジスタの窓 (ドライバに `gf_io` の表がある)。DMA の掃き (`arch_dma_flush`)、待ち (`sys_time_now`)、config (`pci_cfg_*`) は今ある物。**画面の表の行と `pm_geforce_load` は置かない — gf-attach で行と同時に置く** (利用者に見える gfxmode の名前が増えるため)。

### 置く関数 (PowerMac の側、全部 STUB。成功を返さない)

| 関数 | 置くファイル | 呼び手 | 今の戻り | 書く段 |
|---|---|---|---|---|
| `int gfp_route_to_card(void)` | sys/platform/powermac/geforce_port.c | 今ある: backend_geforce.c | -1 | gf-attach |
| `int gfp_route_to_host(void)` | 同上 | 今ある: backend_geforce.c、geforce_module.c | -1 | gf-attach |
| `int gfp_route_check(void)` | 同上 | 今ある: backend_geforce.c | -1 | gf-attach |
| `int gfp_route_select_host(void)` | 同上 | 今ある: geforce_body.c | -1 | gf-attach |
| `void gfp_console_safe(int on)` | 同上 | 今ある: backend_geforce.c | 何もしない | gf-attach |
| `int gfp_route_safe(void)` (弱い宣言) | 同上 | 今ある: geforce_module.c | 0 (安全でない) | gf-attach |
| `int gf_production_identify(struct gf_production_resources *)` | sys/platform/powermac/geforce/resources.c (核だけ) | 今ある: geforce_platform.c `geforce_collect` | 出力を 0 で埋めて -1 | gf-attach |
| `int gfp_map(u32 phys, u32 bytes, volatile u8 **va)` | geforce_port.c | gf-words: instmem_map.c `production_map`、geforce_platform.c `geforce_map`、devinit.c、backend_geforce.c、gf_direct.c | -1、何も写さない | gf-attach |
| `int gfp_unmap(volatile u8 *va, u32 bytes)` | 同上 | gf-words: instmem_map.c `production_unmap` | -1 | gf-attach |
| `int pm_geforce_reserve(int pref)` | 同上 | gf-attach: sys/platform/powermac/display_provider.c `display_provider_boot_reserve` (PC-98 の gfx_surfaces.c と同じ役目: collect → select → map) | -1、何も読まない・書かない | gf-attach |

- 各関数のすぐ上に `/* STUB(gf-attach): <する事> */`。段 gf-build では `gfp_map`・`gfp_unmap`・`pm_geforce_reserve` を呼ぶ者は無い (呼び手は表の段で付く)。
- `gfp_route_safe` は番地を見る使い方 (`!pc98_route_safe || …`) なので PowerMac でも `__attribute__((weak))` で宣言する。

### 今ある関数に付ける印 (注記 1 行だけ、中身は変えない)

| 関数 | ファイル | 後でする事 |
|---|---|---|
| `foundation_read`・`foundation_write` | devinit.c | 16・32 bit を LE の口 (`mmio_rd32_le` ほか) へ |
| `gf_production_mmio` | native.c | 同上 + 恒等をやめる |
| `gf_inst_alloc`・`gf_inst_read32`・`gf_inst_write32` | instmem.c | LE の口へ |
| `push_put`・`push_reserve`・`push_write` | push.c | 値の語は LE の口、バイトから来た語はそのまま。PUT の前の掃き |
| `production_map`・`production_unmap` | instmem_map.c | `gfp_map`・`gfp_unmap` へ |
| `geforce_map` | geforce_platform.c | 同上 |
| `gf_draw_home` (画面への直書きと BAR0 の読み戻し) | backend_geforce.c | 恒等をやめる |
| `gf_direct_put`・`gf_direct_get` | gf_direct.c | 同上 |
| `gf_production_prepare` (BAR の番地を控える所) | devinit.c | 同上 |
| `gf4_cursor_image` | display/cursor.c | 面を LE で読み、LE で書く |

`/* STUB(gf-words): … */` を 17 個 (上の表の関数ごとに 1 つ)。**段 gf-build の後に残る印: `STUB(gf-attach)` 10、`STUB(gf-words)` 17。** gf-words で部品が `gfp_map`・`gfp_unmap` を使い始める時に、その段で import の行も足す。

## 4. 手順

### 4a. 口のヘッダ (新 2 本。contracts に入れない。**1 行に 1 宣言** — 生成器は行頭の記号だけ拾う)

```c
/* sys/platform/pc98/platform_gf.h — 名前を今の関数に当てるだけ */
#include "video/pc98_route.h"
#define gfp_route_to_card     pc98_route_to_gf
#define gfp_route_to_host     pc98_route_to_98
#define gfp_route_check       pc98_route_cell_check
#define gfp_route_select_host pc98_route_select_98
#define gfp_console_safe      pc98_console_set_safe
#define gfp_route_safe        pc98_route_safe
```
```c
/* sys/platform/powermac/platform_gf.h */
int gfp_route_to_card(void);
int gfp_route_to_host(void);
int gfp_route_check(void);
int gfp_route_select_host(void);
void gfp_console_safe(int on);
int gfp_route_safe(void) __attribute__((weak));
int gfp_map(u32 phys, u32 bytes, volatile u8 **va);
int gfp_unmap(volatile u8 *va, u32 bytes);
int pm_geforce_reserve(int pref);
```

### 4b. ドライバと常駐の直し

- backend_geforce.c の include を `"platform_gf.h"` に替え、先頭の `extern int pc98_route_*` の 3 行を消し、`geforce_stop_common`・`geforce_init`・`geforce_enter` の中の呼出しを `gfp_*` に替える。geforce_body.c (`route98`) と geforce_module.c (`heat_stop_consume`・`geforce_return`) も include と呼出しを同じに替える。
- gf_wc.c `serial_puts` → `serial_puts_polled`。geforce_module.c `PIT_HZ` → `OS32_TICK_HZ` (同じ 100 Hz)。
- geforce_module.h ほか contracts の 15 本には触らない (1 行足すだけで部品の値が変わる)。

### 4c. import の定義を 1 本にする (写しの def は作らない)

1. tools/gen_sqlite_imports.py の `generate` で、番号と値の計算の前に on で絞り、on の欄を外す: `rows = [{k: v for k, v in r.items() if k != 'on'} for r in doc['imports'] if r.get('on', platform) == platform]` (`platform = target.split('-')[1]`)。`gen_kdebug_imports.py` の `import_rows` と同じ意味。1 つの関数を両方から使えるなら共用する。
2. geforce_imports.def: `pc98_route_to_gf`・`pc98_route_to_98`・`pc98_route_cell_check`・`pc98_route_select_98`・`pc98_console_set_safe` の 5 行に `"on": "pc98"`。**末尾に** PowerMac だけの 6 行を `"on": "powermac"` で足す: `gfp_route_to_card`・`gfp_route_to_host`・`gfp_route_check`・`gfp_route_select_host`・`gfp_console_safe` (source は `sys/platform/powermac/platform_gf.h`) と `arch_dma_flush` (source は `sys/arch/ppc/arch_cpu.h`)。今ある行の順は変えない。
3. atapi_imports.powermac.def を atapi_imports.def に畳む: 今の 3 行の順を保ち、PowerMac だけの 5 記号 (ppc_load8・ppc_store8・ppc_sync・pm_ide_window・pm_atapi_bank) を末尾に `"on": "powermac"` で足す。atapi_imports.powermac.def を消す。PowerMac の atapi.mod の番号と値は変わってよい。
4. 関数 `definition_for` と build/module.mk の `$(wildcard …$(PLATFORM).def)` を消す。`.powermac.def` はほかに無い【確】。
5. 条件: PC-98 の全部品で、生成される `*_imports.h` の `*_IMPORT_COUNT`・`*_MODULE_ABI_GEN` と import の表が前と同じ (生成物の git diff が PC-98 で空)。

### 4d. ビルドの定義

| 所 | 直し |
|---|---|
| modules.mk の MOD_geforce_ON・NEED | `ON := pc98 powermac`。`NEED` は PowerMac だけ EXEC (Rage 128 と同じ)。書式は modules.mk の USB と同じ形にし、PC-98 の値に空白を残さない |
| modules.mk の MOD_geforce_CFLAGS の後 | PowerMac の時だけ: `MOD_geforce_TREE_SRCS` から `sys/platform/pc98/%` を filter-out、`MOD_geforce_LDFLAGS := --defsym memcpy=kmemcpy --defsym memset=kmemset`。`TREE_SRCS` の行は触らない。部品が `gf_production_identify` を引いて未解決になったら止めて報告 |
| modules.mk (新しい印) | `MOD_geforce_SHIP := pc98` (配る機種の印。無い部品は今のとおり全部の機種) |
| build/platform/powermac.mk の後 | `C_PLATFORM_EXEC +=` に常駐 5 本・geforce_port.c・`sys/platform/powermac/geforce/resources.c`・`diag/recover_gf_locate.c`・`sys/dev/pci/pci_locate.c` (後ろの 2 本は PC-98 と同じ `-DGF_PRODUCTION`)。`-I sys/dev/video/geforce` も PowerMac の行に |
| sys/conf/features/kdebug.mk | `ifeq ($(PLATFORM),pc98)` を外し、debug_probe.c を両機種に |
| build/sources/common.mk | `sys/hal/gfx/monitor.c` を PENDING の組から共通の EXEC の組へ (PC-98 の一覧の中の並びが変わらない置き方で。変わるなら止めて報告) |
| build/arch/ppc-sources.mk、build/sources/ownership.mk | gf_wc.c が呼ぶ `arch_video_wc_*` のため、今ある sys/arch/ppc/video_wc.c (いつも 0 = 使えない) を `C_ARCH_EXEC` に足し、用途だけの登録の行を消す (試しのリンクで見つかり、PM が決めた) |
| build/select.mk・features/geforce.mk・geforce-pc98.mk | 触らない。PowerMac の `FEATURE_GEFORCE` は 0 のまま |
| build/sources/ownership.mk | 新しい本と、PowerMac にも在る記号の持ち主の行 |

### 4e. 配らない仕組み

- ppc-powermac.mk の `HD_MODULES` を「`MOD_BUILT` のうち `MOD_<名前>_SHIP` が無いか、今の機種を含む物」にする。`bound/geforce.mod` も作らない。root の一覧 (KB_ROOT_*) と build/core.yaml の PowerMac の荷物には足さない。
- tests/infra/ppc_install_media.py は `MOD_BUILT` でなく同じ「配る部品」の一覧を make から引く。

### 4f. 警告

- build/config.mk の `KERNEL_CFLAGS` を `-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers` にする (**`CFLAGS_COMMON` には置かない** — userland に及ぶ)。build/arch/ppc.mk の `-Wextra` を消す (`-Werror` は残す。x86 は -Werror が無いので、新しい物は警告として出る)。
- 直すのは sign-compare の 3 件: sys/kern/console/console.c、sys/dev/ata/ide.c、sys/dev/video/trident/accel.c。直したら ppc-powermac.mk の ide.o と console.o の `-Wno-sign-compare` を外す。fep の ime_dict.o の `-Wno-type-limits` と sqlite の s_roundPackToF64.o の `-Wno-unused-label` は外して組んで、通れば外す。
- PC-98 で今の -Wall でも出ている 5 件 (bios_snapshot.c、softfloat の 2、hostdrvfs.c の 2) は触らない。geforce の 16 本はソースを直さない。
- 製品のビルドで使われない static 関数の警告 (PowerPC の -Werror で止まる) は、その関数を持つ `#include` か定義を、呼び手が入っている今ある `#ifndef GF_PRODUCTION_DECODE` などの囲みの中へ移して直す。新しい条件・警告を消す印は足さない。diag/gfinit_decode.c の `lib/crc32_core.inc` がこれに当たる (実装で見つかり、PM が決めた)。
- sqlite の s_roundPackToF64.o の `-Wno-unused-label` は、外すと組めないので残す。

### 4g. 行数とファイル数

| | 行 | ファイル |
|---|---|---|
| 新しい本 (ヘッダ 2、geforce_port.c、PowerMac の resources.c) | 約 75 | 4 |
| ドライバ・常駐の直し + 印 17 | 約 40 | 10 |
| import (生成器、def 2 本、module.mk、消す 1 本) | 約 60 (消す 40) | 5 |
| ビルド・配らない仕組み・検査の表 | 約 40 | 8 |
| 警告 (旗 2、直し 3、緩めを外す) | 約 10 | 6 |
| 文書 (docs/design/drivers/video/geforce に「ビルドだけ、動作は未確認」) | 約 15 | 1 |
| 計 | **約 240** | **約 34** |

## 5. 読み込まない・触らない・リンクの証拠

- 読み込まない: PowerMac の画面の表に行が無いので `geforce_module_load` を呼ぶ道が無い。触らない: `geforce_collect` を呼ぶ者が無く、`gf_production_identify` は config も読まない。
- 証拠 (1 回だけ、製品の旗に入れない、別の出力の置き場で): `KB_KEEP_RESET` に `-Wl,--undefined=geforce_module_load -Wl,--undefined=geforce_collect -Wl,--undefined=geforce_map -Wl,--undefined=geforce_boot_reserve` を渡して核をリンクし、未解決 0 と核の増分を記録する。部品は `geforce.elf` の未解決が 0 である事を見る (import も部品の中のスタブで解決する)。

## 6. 大きさ

- 今 (x86)【確】: geforce.mod 284,032 バイト、メモリ上 421,888。PowerPC の見込み【推】: 340〜430 KiB、メモリ上 480〜560 KiB。上限: 524,288・786,432、再配置 16,384 件。
- 測って報告する物: ファイルとメモリ上の大きさ、再配置の数、核の増分 (製品の像と証拠のリンク)。越えたら止めて報告する (上げる・`--gc-sections`・-Os は PM が決める)。

## 7. 回す検査 (今ある物だけ)

両機種の `make all`。build_sources (`--gate weekly` で PowerMac も)・include_layers・link_layers・c_dialect・ppc_install_media・collection_contract の表。import の生成器を触るので kdebug・hwdev・sqlite の生成物が PC-98 で変わらない事。

## 8. 後の段

| 段 | 何をするか | PC-98 の生成物 | 行 / ファイル |
|---|---|---|---|
| gf-words | 語の読み書きを LE の口へ、装置の番地の恒等を `gfp_map` へ、push の「値の語」と「バイトの列」を分ける、中継領域の掃き。カードは LE のまま。印 17 を消す | **変わる** (Ra266 の実機で確かめる) | 300〜450 / 約 25 |
| gf-attach | STUB 10 を埋める。画面の表の行と `pm_geforce_load` を置く。`MOD_geforce_SHIP` に powermac を足す | 変わらない | 約 300 / 約 10 |
| gf-g4 | G4 の実機で受入。カードが決まってから | — | — |

## 9. 未決

1. gf-words の担当と時期。推奨: 本線 (毎日触っている push.c・instmem.c に入り、Ra266 の実機が要る)。
2. PowerMac の番地の地図 (BAR1 の 256 MiB の置き場) は gf-attach の前に要る。段 gf-build には影響しない。
3. monitor.c を共通の組へ移す時に PC-98 の一覧の並びが変わる場合の扱い (4d。変わるなら止めて報告)。
