# build/ — 設計
> 状態: **現行 (2026-10-31)** — 出所: GF6200_VPLL_PROBE・HWDEV_CORE_API・HWDEV_DESIGN・SLIM_HWDEV_DESIGN・GFX_MODES_DESIGN・VER_INFO_DESIGN (D1 で移した)
ソース: `build/`

gfinit*.c/.h の全関数・データ、recover_gf.c の template/許可表/式/固定 plan
ソース位置を維持して HWDEV 像へリンク。

### hwdev

有効化はビルド定義 `GF_VPLL_PROBE=1` のみ（既定0、追加経路は条件コンパイルで除外）；有効版のGF profileに専用version=56504C03hを割り当て整合検査も対応

- 入口: `make GF_VPLL_PROBE=1 gf-vpll-probe` → `$(BUILD_OUT)/gf-vpll-probe/{kdebug.bin,hwdev.mod}`。診断の object・ELF・map・pair.h はその下に分け、-DGF_VPLL_PROBE=1 は診断の対象のレシピだけ。既定の all と成果物は変えない。診断の core は既定の vmkernel.lz4 に対して pack し、gen_hwdev_pair.py で組を作る (カーネルは組み直さない)。世代は据置き、GF profile の version=56504C03h と profile CRC・image/pair の CRC は既存の生成器で出す (build/kdebug.mk、build/hwdev.mk、tools/gen_hwdev_pair.py)。

- gfinit.c・gfinit_resources.c は `sys/platform/pc98/kdebug/generated/kdebug_import_macros.h` を取り込むが getter マクロは使っていない — 取り込みを HWDEV の生成物に差し替える。

> [要確認: 計画の時制?]

- `build/hwdev.mk` は同じ machine/ABI flags で GF 部品オブジェクトを別にコンパイルし、`hwdev_main.o` と専用 imports を `build/out/hwdev/hwdev.elf` (map 同居) へリンク、`build/out/hwdev.mod` へ pack する。`build/hwdev.ld` は HWDEV slot 配列を data 先頭に置く。

- kdebug.binのrecover.o（build/kdebug.mk）は無変更。表と展開コードはbuild/hwdev.mkのhwdev側だけ。

gfinit_decode.oだけ末尾に-Osを付けるtarget-specific KERNEL_CFLAGSをbuild/hwdev.mkへ追加。
- R1は通常版と同じ.oを使う（build/hwdev.mk）ため、指定は$(HWDEV_OUT)/gfinit_decode.oの1か所で足りる。

> [要確認: 計画の時制?]

- decode の target-specific KERNEL_CFLAGS は private とし、末尾の -Os が共有の契約生成などの前提ターゲットへ継承されないようにする；通常版と R1 は従来どおり同じ gfinit_decode.o を使う。

### kdebug

gcap/math、NIC trace、selftest、CRT、main、peek、window、recover/profile、
imports を同じ像へリンク。kexports は kernel 側

### module

部品 (.mod) は `sys/conf/modules.mk` の行で宣言し、`build/module.mk` の共通の規則で組む ([MODULE_BUILD_DESIGN](../../decisions/build/MODULE_BUILD_DESIGN.md))。import の生成が読むヘッダは depfile が持つので、依存の一覧を手で書かない。個別の mk で組むのは、`MK` を持つ PC-98 の kdebug と hwdev。SQLite は両機種とも共通の規則で組む。GeForce の起動用と受入用の規則は `build/geforce-pc98.mk` に置く。

### kernel

- build/kernel.mk は .FORCE で tools/gen_build_id.py を実行し、内容変更時だけ build_id.c を更新。

## 索引

- [build/select](select.md) — ソースの持ち主の一覧・像の構成の軸・順の式
- [追跡ファイルの所属と像への依存](ownership.md) — P2 の問い合わせと構造の関門
- [空の x86 機種での共通 C の調査](pcat.md) — 検査専用の pcat と証跡の読み方
- [HAL の契約と実装の配置](hal_layout.md) — W10 と P8 の境界、D-4 の推奨案
