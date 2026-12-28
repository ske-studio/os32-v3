# カーネルの構築規則

## ソースとコンパイル

`build/select.mk` が所有者・機能・像からソースと探索先を選ぶ。共通ソースは
`build/sources/common.mk` に足し、新しい探索先が必要なら同じファイルの
`INCLUDE_COMMON` にも足す。生成した KAPI と FEP 無効時の exec も
`ime.h` を読むので、`sys/kern/ime` は常に探索する。

`build/config.mk` の `kernel_cc` は共通の `KERNEL_CFLAGS`、像の旗、
ソース別の `TU_CFLAGS_<パス>`、対象別の `TU_CFLAGS`、`INC_KERNEL` の順で渡す。
差し替え入力でも旗は元のパスで選ぶ。FatFs の `ff.c` は専用のヘッダを優先し、
`shell_service.c` は戻り番地で呼び手を確認するため両機種で尾呼出しを禁止する。
CPU の旗は `build/arch/`、機種の旗は `build/targets/` に置く。
PowerMac の生成ヘッダは `INC_KERNEL` の先頭に置く。

## 機種と像ごとに残す規則

- PC-98 の通常・R1 と PowerMac の通常・HDD は出力先、生成待ち、入力の差し替えが違う。
  各規則から同じ命令を呼び、規則を `define` と `eval` で生成しない。
  `PROFILE_MAKEFILES` で読み込んだ構築規則の変更を追い、ヘッダは各出力の
  `.d` で追う。PowerMac はリンクスクリプトと診断用オブジェクトも対象にする。
- リンク順と map の指定が異なる。PowerMac は root と対にし、HDD はその対の値を引き継ぐ。
  共通のリンク関数は設けず、通常・HDD・音源試験で `KB_LINK_FLAGS` を共有する。
  監査と対の生成に渡す命令を保つため、コンパイラ経由のリンクを維持する。
  PC-98 のリンク旗は `LDFLAGS` に置く。
- PC-98 の C 用の強制 include はリンカ入力に混ぜられないため、配置の前処理と
  sed を残す。CPU 固有のアセンブラ、ローダ、媒体の生成も各機種で扱う。
  旗の印は監視する値が違うので統合しない。kdebug の部品規則の整理は import 表と一緒に扱う。

## IDE の旗の確認

PC-98 に `-DOS32_FEATURE_IDE` を渡すと SASI 形式の 256 バイトセクタを
判別できなくなる。両機種を同じ構築 ID と時刻で clean から組み、次を確認する。

1. `git grep -n DOS32_FEATURE_IDE -- build sys/conf ':!build/shell.mk'` は PowerMac の 1 行だけ。シェル用の定義は対象外。
2. PC-98 の `build/out/config/selection.flags` に `-DOS32_FEATURE_IDE`、`-DOS32_FEATURE_EXEC`、`-DOS32_FEATURE_LOOP` がない。
3. `tests/support/product.py` の `recipes()` で PC-98 の通常・R1・部品の全引数にこの 3 定義がなく、PowerMac の `ide.o` に `-DOS32_FEATURE_IDE=1` がある。
4. PC-98 の通常・R1 の `sys/dev/ata/ide.o` をそれぞれ変更前と `cmp` で比べる。

## 今は作らない物
R1 に通常の像のファイル別の旗、PC-98 の `-Wextra -Werror`、PowerMac の unit stamp と link_guard、`OS32_FEATURE_IDE` の改名は別に決める。
`ime.h` の契約と状態の分離と `sys/include` への移動、常に 1 の `KBOOT_SH`・`KBOOT_LINK`・`PM_KDEBUG` の整理、hwdev・geforce の規則、KAPI の生成先の統一、新しい検査も別に決める。
