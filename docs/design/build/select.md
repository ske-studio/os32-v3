# build/select.mk — カーネルのビルドを 1 系統にし、像の構成の軸を作る (BUILD_UNIFY_DESIGN)

> 状態: **現行 (2026-11-17)** — 出所: 機種依存の分離の作り直しの 2 段目 (ユーザー決定 2026-11-17「共通ソースが機種ヘッダを読む数 0・ビルド 1 系統・入口の骨格 1 本」)。Opus 5.5 のレビュー 2 回で確定。段 1a〜5 は実装済み。§1 の実物は段 1a の前 (origin/main `75c7c6f69`) の姿。
ソース: `build/select.mk`、[sys/conf/images/](../../../sys/conf/images/)、`build/sources/`、`build/arch/`、`build/platform/`、[sys/conf/features/](../../../sys/conf/features/)、`build/targets/ppc-powermac.mk`

## 1. 実物 (origin/main `75c7c6f69`)

- x86-pc98: `C_SELECTED = C_COMMON C_ARCH C_PLATFORM C_FEATURES`、`C_KERNEL = filter(C_SELECTED, C_ORDER_LEGACY C_ARCH_NEW C_PLATFORM_NEW) C_PLATFORM_NEW C_DIAGNOSTICS` (`build/select.mk`)。そのあと `build/kernel-objects.mk` が `sys/platform/pc98/tsc_math.c`・`tsc_clock.c`・`sys/net/rx_work.c` を後ろに足す。`build_profile.py` の `C_KERNEL` は 376 本で、`build_profile_x86.json (旧版 060af0634e08)` が並びを固定している。共通の場所の物は 164 本。
- PowerPC の製品の像は、この時点では独立の Makefile の手書きの一覧 (段 5 で `build/targets/ppc-powermac.mk` に畳んだ)。`KBOOT_LINK ?= 1` なので旗が無い時の像は link。

  | 像 | 旗 | 出力 (`build/out/` の下) | .S | .c |
  |---|---|---|---:|---:|
  | core | `KBOOT_LINK=0` | `ppc-kboot` | 9 | 63 |
  | neg1 | `KBOOT_LINK=0 NEGATIVE=1` | `ppc-kboot/neg1` | 9 | 63 (core と同じソース) |
  | link (既定) | — | `ppc-kboot/link` | 9 | 69 |
  | shell | `KBOOT_SHELL=1 KBOOT_LINK=0` | `ppc-kboot/shell` | 12 | 203 |
  | sh | `KBOOT_SH=1 KBOOT_LINK=0` | `ppc-kboot/sh` | 12 | 238 |
  | link-sh | `KBOOT_SH=1` | `ppc-kboot/link-sh` | 12 | 244 |

- 6 像のソース (.S 12 本・.c 254 本) は、条件 always 66・LINK 10・NOLINK 4・EXEC 143・NOEXEC 2・USERSHELL 35・CLI 2・USERSHELL かつ LINK 2・USERSHELL かつ LINK 無し 2 で過不足なく割り付けられる。5 種の並びを全部再現する 1 本の全順序が作れる (実測)。
- x86 の共通 164 本のうち PowerPC の像に入っているのは 115 本、入っていないのは 49 本 (ext2 7・fat 3・hostdrv 1・`serialfs_session.c`・gfx 8・init 5・kapi 4 (`kapi_generated.c`・`kapi_db`・`kapi_sys`・`kapi_osri`)・`gui.c`・`irq.c`・`irq_math.c`・`kaudit.c`・`kselftest_report.c`・module 4・`ktime.c`・`time_math.c`・`ver_collect.c`・`ver_format.c`・lib 4・mm 3)。
- 独立の Makefile を直に呼ぶ道具は 42 本、`KB_MUT_*` を使う物は 13、`KBOOT_*` を渡す物は 22。
- `ARCH=ppc PLATFORM=powermac` の select 側は compile だけの計測で、製品と別の集合を選ぶ。`FEATURE_*` 15 個は全部 x86-pc98 に固定 (`build/select.mk`)。`build/targets/x86-pc98.mk` は機能に 0 があると `kernel-compile` 以外を止める。

## 2. 到達点

SerialFS の入口 `serialfs_session.c` は USERSHELL で共有する。前景の UART・82557 を持つ `sfs_session_fg.c` は PC98_PENDING で選ぶ。


1. ソースの持ち主の一覧は 1 か所。x86 も PowerPC もそこから選ぶ。
2. 像の構成は `IMAGE` の値 1 つで決まる。arch・platform と独立の軸。
3. `make ARCH=ppc PLATFORM=powermac IMAGE=<名>` が PowerPC の製品の像を組む。手書きの一覧と compile だけの計測は無い。

## 3. 像の構成の軸

### 3-1. 像と機能

`sys/conf/images/ppc-flags.mk` が名前と旗を照合し、正規化した像の機能を `sys/conf/images/<名>.mk` から選ぶ。

| 像 | 指定例 | LINK | EXEC | USERSHELL | USB | LOOP | IDE | PC98_PENDING | 出力 (build/out 以下、PowerPC) |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| pc98 | x86-pc98 既定 | 1 | 1 | 1 | 0 | 1 | 1 | 1 | — |
| powermac | PowerMac 既定、または IMAGE=powermac | 1 | 1 | 1 | 1 | 1 | 1 | 0 | ppc-powermac |
| kboot-link-sh | KBOOT_SH=1 | 1 | 1 | 1 | 1 | 1 | 1 | 0 | ppc-kboot/link-sh |
| kboot-core | KBOOT_LINK=0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | ppc-kboot (NEGATIVE=1 は neg1) |
| kboot-link | KBOOT_LINK=1 | 1 | 0 | 0 | 0 | 0 | 0 | 0 | ppc-kboot/link |

互換名 `kboot-sh`・`kboot-shell` と旧旗 `KBOOT_LINK=0` に `KBOOT_SH=1` または `KBOOT_SHELL=1` を加えた指定は、いずれも kboot-link-sh に正規化する。旗の衝突と NEGATIVE の併用は正規化前に検査する。
像の機能はコマンドラインから上書きできない。USERSHELL・USB・LOOP は EXEC を必要とする。

- `KNOWN_FEATURE_VARIABLES` は今の 15 個のまま変えない (`build/targets/x86-pc98.mk` の「0 があれば止める」が読む。このファイルは `test_sep5_boot.py (旧版 31277df0731b)` が基点 `3ebbd208` とバイト単位で固定しているので触らない)。像の機能は `IMAGE_FEATURE_VARIABLES` に持ち、未知の `FEATURE_*` の検査は両方を見る。`kernel-objects.mk` の SELECTION_STAMP には `IMAGE=<名>` を足す。

### 3-2. 持ち主

共通の場所の物は `build/sources/common.mk` に機能ごとの組で宣言し、`C_COMMON` は選ばれた組の和にする (`C_SELECTED` の式は変えない)。

PowerMac の機種別集合は `build/platform/powermac.mk` が持つ。製品とシェル互換像では C_PLATFORM_USERSHELL が常駐シェルの起動・入力・HostFS を選ぶ。

持ち主を決めた物:

| ソース | x86 | PowerPC | 理由 |
|---|---|---|---|
| `sys/input/keymaps/hid_jp.c` | `C_PLATFORM` (pc98.mk、今のまま) | `C_PLATFORM_USERSHELL` (powermac.mk) | 今の x86 の持ち主が platform。置き場と持ち主の食い違いは置き場の段で直す |
| `sys/platform/pc98/time/cpu_calibrate.c` | `C_ARCH` (x86-sources.mk、今のまま) | `C_ARCH_EXEC` (ppc-sources.mk) | 同上 (今の持ち主が arch) |
| `sys/net/nic.c` | `C_COMMON_CORE` (pc98-devices.mk から外す) | 同じ | 両 arch の全部の像に入る |
| `sys/net/link.c`・`link_notify.c`・`host_mailbox.c`・`nic_rx.c`、`sys/dev/base/dev.c`、`input/hal/legacy_*`、`sys/kern/port_service.c`・`serial_diag.c` | `C_COMMON_LINK`・`C_COMMON_EXEC` (pc98-devices.mk から外す) | 同じ | PowerPC の像も使う共通の物 |
| `sys/net/rx_work.c` | `C_COMMON_LINK`。`kernel-objects.mk` の足しは消し、並びは §4 の末尾の一覧で保つ | 同じ | |
| `sys/platform/pc98/tsc_math.c`・`tsc_clock.c` | `C_PLATFORM` (pc98.mk)。`kernel-objects.mk` の足しは消す | — | rx_work と同じ末尾の一覧で並びを保つ |
| `sys/kern/kstring_c.c` | `C_COMMON_CORE` に在り、x86 は順の一覧に無いので今までどおり落ちる (`KSTRING_C_SRC` の仕組みは変えない) | kboot の順の一覧に在る | 今の振る舞いを保つ |
| `sys/kapi/kapi_generated.c` | `C_COMMON_PC98_PENDING` | 入らない (生成した物を `KB_EXTRA` で組む、今のまま) | |
| `sys/kern/exec/legacy_guest_absent.c` | `FEATURE_V86=0` かつ `FEATURE_EXEC=1` の時 (`select.mk` に EXEC の条件を足す) | 同じ式で powermac・kboot-link-sh に入る | core・link には今も入っていない |

x86-pc98 の既定の `C_KERNEL` 376 本は並びごと変えない (`build_profile_x86.json` を 1 字も変えない)。`FEATURE_PC98_DEVICES=0` などを付けた問い合わせでは、移した 10 本が残る (機種の装置ではないので、それが正しい)。

## 4. 順の式

`build/sources/order.mk` は実機種の `PLATFORM` で順を決める。探索先の `INC_MACHINE` を変えても順は変わらない。
PC-98 の C は本体、診断、末尾の順で、本体と末尾は選択した語だけを表の順で通す。
ASM とモジュールも PC-98 だけが順表を持つ。他機種は選択した集合の順を使う。

```make
C_SELECTED = $(C_COMMON) $(C_COMMON_EXEC_HOOKS) $(C_ARCH) $(C_PLATFORM) $(C_FEATURES)
ifeq ($(PLATFORM),pc98)
C_KERNEL = $(filter $(C_SELECTED),$(C_ORDER_LEGACY)) $(C_DIAGNOSTICS) $(filter $(C_SELECTED),$(C_ORDER_TAIL))
ASM_KERNEL = $(filter $(ASM_ARCH) $(ASM_FEATURES),$(ASM_ORDER_LEGACY))
else
C_KERNEL = $(C_SELECTED)
ASM_KERNEL = $(ASM_ARCH) $(ASM_FEATURES)
endif
```

`build/select.mk` は `IMAGE_ORDER` が `kboot` の時に `image_owned` で CPU・機種の入力を選び、
`GAS_KERNEL = $(GAS_SELECTED)` とする。PowerMac の ASM 列は空。

試験の構成から実機種を引く式は `tests/support/product.py` の
`cpu, machine = product_target(config)`。pc98 は x86 と pc98、
`tests/support/media.py` の `PPC` 各構成は ppc と powermac を返す。
`TARGETS` には検査専用の x86 と pcat もある。製品照会では pcat と未知の構成を拒否する。
所有の照合は CPU 固有なら左、機種固有なら右を使う。翻訳先は `CLANG_TARGET[cpu]` で引く。

## 5. 段

以下はビルド統合当時の実装記録。現行の像と出力は §3-1 を参照。

### 段 1a — PowerPC の一覧を所有者集合から引く

- PowerPC の像の規則 (`build/targets/ppc-powermac.mk`) は一覧 (`KB_ASM`・`KB_ARCH`・`KB_PLATFORM`・`KB_COMMON`・`KB_GEM`・`KB_C` の足し引き) を持たず、`select.mk` の `GAS_KERNEL`・`C_KERNEL` を引く。旗から `IMAGE` を決めるのは `sys/conf/images/ppc-flags.mk`。**変数・既定 (`KBOOT_LINK ?= 1`)・出力の置き場は変えない**。

  ```make
  # sys/conf/images/ppc-flags.mk
  KB_IMAGE := $(if $(filter 1,$(KBOOT_SH)),$(if $(filter 1,$(KBOOT_LINK)),kboot-link-sh,kboot-sh),$(if $(filter 1,$(KBOOT_SHELL)),kboot-shell,$(if $(filter 1,$(KBOOT_LINK)),kboot-link,kboot-core)))
  override IMAGE := $(KB_IMAGE)
  # build/targets/ppc-powermac.mk
  KB_ASM := $(GAS_KERNEL)
  KB_C := $(C_KERNEL)
  ```

  `KB_INC_EXTRA` の条件 (`-Inet` は LINK の時、exec の `-I` の群は EXEC の時)・`KB_EXTRA`・TU ごとの旗・KAPI の生成・`memmap_layout.h`・RAM root (`RAM_ROOT_C` は `build/ram-root.mk` が持つので、その分は `C_PLATFORM_EXEC` に `$(RAM_ROOT_C)` として載せる)・`kboot_audit`・`KB_MUT_*`・`kb-user` は今の規則のまま残す (条件は `KB_EXEC`・`KBOOT_*` のままでよい)。
- 確かめ:
  - x86: `build_profile_x86.json` が不変 (`build-selection-host`)。手元で `tools/build_compare.py` で kernel.bin と部品が一致。
  - PowerPC: 6 像の `KB_ASM`・`KB_C` の並びを `build_profile_ppc.json (旧版 80da850b3508)` に固定し、`test_build_selection.py` が `make ARCH=ppc PLATFORM=powermac` から引いて比べる (段の前の木で取った値を fixture にする)。手元で 6 像の `PPCKERN.ELF` の sha256 が前後で同じ。今の `test_build_selection.py` がそのまま通る)。
  - `test_remote_x9.py (旧版 4838ab51f6b8)` (`build/targets/ppc-powermac.mk` の本文に `sys/kern/console/con_sink.c` があること) は、`select.mk` から引いた `kboot-link-sh` の `C_KERNEL` に在ることに書き換える。
  - CI: check (ppc-compile・ppc-qemu)・build。
- 触るファイル: `build/images/*.mk` (7)、`build/sources/common.mk`・`order.mk`、`build/select.mk`、`sys/conf/features/pc98-devices.mk`、`build/platform/pc98.mk`・`powermac.mk`、`build/arch/ppc-sources.mk`、`build/kernel-objects.mk`、`build/targets/ppc-powermac.mk`、`test_build_selection.py (旧版 4c986200fe5f)`・`test_remote_x9.py`・`fixtures/build_profile_ppc.json`、`tools/ops/check_arm_compile.py` は触らない (`KSTRING_C_SRC` の前提は同じ。`config.mk` だけの問い合わせの対象集合には、`kernel-objects.mk` が後から足していた `tsc_math.c`・`tsc_clock.c`・`rx_work.c` の 3 本が増え、実際の `C_KERNEL` と同じになる)。`build/targets/ppc-powermac.mk` の .o と `PPCKERN.ELF` は、一覧と順を持つ .mk (`KB_SELECT_MK`) を前提に持つ (一覧を変えたら組み直される)。

### 段 1b — compile だけの計測を消し、`make ARCH=ppc` を製品の入口にする

- `C_COMMON_COMPILE_ONLY_PPC` は PPC 製品外の共通ソースを `common-compile` で検査する。
- compile だけの計測は持たない。共通のソースが機種のヘッダを読まないことは層の検査 `include_layers` が、PowerPC でも組めることは 登録検査 `python3 -B -m tests.infra.ci run --check ppc_common_compile` が見る。
- 最上位の `make ARCH=ppc PLATFORM=powermac [IMAGE=kboot-*] [旗] [kernel]` が製品の入口。最上位の `Makefile` が `build/config.mk` (→ `select.mk`) と `build/targets/ppc-powermac.mk` を 1 回ずつ読む (別の Makefile への sub-make は挟まない)。
- root の像に入るユーザーのバイナリ (`kb-user`) は、この make の `build/ppc-user.mk` の置き場 `PPC_USER_OUT` が像の置き場 `KB_SH_OUT` と同じならそのまま組む。違う時 (link の像は置き場と profile が別) は、置き場と profile を替えて同じ `Makefile` を呼ぶ。
- 最上位の ARCH=ppc の `kernel-compile` は拒否する (像を組むのは `kernel` の旗と出力だけ。`build/targets/ppc-powermac.mk` は `build/kernel-objects.mk` を読まない)。x86 の式から、定義する所が無くなった `C_PLATFORM_NEW` を外した。
- 確かめ: `test_build_selection.py` (最上位の ARCH=ppc の `C_KERNEL`・`GAS_KERNEL` が `kboot-link` の固定した並びと同じ、ARCH=ppc に `IMAGE=pc98` は拒否)、PowerPC の 6 像の `.o` が前と同じ、CI の ppc-compile・ppc-qemu。

### 段 2 以降

| 段 | 中身 | x86 の確かめ | PowerPC の確かめ |
|---|---|---|---|
| 2 (済) | `exec_*.h` 16 組を arch の軸から外す。フックの 14 組は `exec/exec_<名>.h` と `exec/absent/exec_<名>.c`、CPU・配置の 2 組は契約の固定名 `arch_exec_cache.h`・`arch_exec_kapi.h`。設計は [exec/exec_hooks.md](../exec/exec_hooks.md) | 機械語は変わらない → `tools/build_compare.py` で全部一致 | `.o` が置き場の名前を除いて前と一致、ppc-qemu |
| 3 (済) | 順の一覧を 1 本に: PowerPC の像は順の一覧を持たず、所有者集合の順で並べる (`C_ORDER_KBOOT`・`GAS_ORDER_KBOOT` を削除)。順の一覧は x86 の `C_ORDER_LEGACY` だけ | 不変 | 配置が変わる → PowerPC の検査 (QEMU を含む) の全部 |
| 4 (済) | `-D` の名前の差し替え 11 件を口へ: `kprintf` はカーネルの診断の出力で行き先は機種が決め、端末に必ず出す物は `console_printf` (PowerMac の exec を持つ像は `sys/platform/powermac/log_printf.c` が `kprintf` を作る)。コンソールの鏡・UTF-8 の道・fd 1 の出力先は機種ごとの固定名 `platform_console.h`。設計は [lib/kprintf.md](../lib/kprintf.md) | 機械語は名前と契約の指紋だけが変わる (`tools/build_compare.py`) | 配置が変わる → PowerPC の検査 (QEMU を含む) |
| 5 (済) | 像の規則を `build/targets/ppc-powermac.mk` に畳み、独立の Makefile を削除。道具は `make ARCH=ppc PLATFORM=powermac` に旗か `IMAGE=<名>` を付けて呼ぶ。試験が規則・旗の対応の写しを差し替える口は `TARGET_MK`・`PPC_FLAGS_MK`。出力の置き場 `build/out/ppc-kboot/<像>/` は変えない | 不変 | PowerPC の `.o` が前と同じ (workflow `sep`)、ppc-compile・ppc-qemu |
| 後 | `PC98_PENDING` の 49 本を include を直した順に本来の機能へ。入口の統合で `#if KBOOT_*` を機能の値に | | |

## 6. 未決

ユーザー判断が要る物は無い。特務 PM が決めた物: 像の名前、USB を別の機能にすること、未移行の 49 本を 1 つの組で持つこと、段 1a で入口・出力・最上位の ARCH=ppc の振る舞いを保つこと。
