# TASK_PPC_SEP — 機種・CPU の分離の今の仕組みと残件

> 状態: **受入完了 (2026-11-17)** — 完了の基準 3 つを満たした。段の計画・比較・受入の記録はアーカイブへ移した。実装と取り込みの決まりは [PPC_IMPL_RULES](../../decisions/ppc/PPC_IMPL_RULES.md)。
> 完了の基準: (1) `include_layers` の違反が x86-pc98・ppc-powermac の両方で 0、(2) ソースの選択が `build/select.mk` の 1 か所で入口の Makefile が 1 本、(3) 入口の骨格が `sys/kern/init/kernel_start.c` の 1 本 (ユーザー決定 2026-11-17)。

**表の形の決定 (案 D、ユーザー 2026-11-07)**: OS32 のソフトの表の形式は全機種で x86 の 2 段の表と同じにし、PowerPC はそれを読んでハードの表へ写す。別の CPU・アドレス幅・大きいページでこの形が制約になる時に見直す。

## 現在地 (2026-11-17、分離の作り直しの後)

| 完了の基準 | 今の形 | 番人 |
|---|---|---|
| 共通のソースが機種・装置のヘッダを読まない | 層の検査の違反は x86-pc98・ppc-powermac とも 0。共通が装置の関数を使う所は `include/<名>_contract.h`、機種ごとに差し替えるヘッダは固定名 `platform_<名>.h`、機種のソースは持ち主の置き場 | `include_layers` (直し方は設計書 `docs/design/tools/check_layers.md` §8) |
| 共通の置き場のソースは両方の arch で組める | PowerPC の像に入っていない共通のソース (`C_COMMON_PC98_PENDING`) も PowerPC のコンパイラを通す | `make ppc-ci-image` の `common-compile` (CI の ppc-compile) |
| ビルドのソースの選択は 1 か所、入口の Makefile は 1 本 | 所有者集合 `build/select.mk` (共通・arch・platform・機能)。PowerPC の像は最上位の `make ARCH=ppc PLATFORM=powermac [IMAGE=kboot-*] kernel` で、規則は `build/targets/ppc-powermac.mk`、像は名前か旗 (`sys/conf/images/ppc-flags.mk`) で選ぶ | `build-selection-host` (設計書 `docs/design/build/select.md`) |
| 入口の骨格は 1 本 | `sys/kern/init/kernel_start.c` (局面の中身は `sys/platform/pc98/kernel.c`・`sys/platform/powermac/ppc_kernel.c`) | 設計書 `docs/design/init/kernel_start.md` |


`sys/include/memmap.h` の PC-98 だけの番地 (リアルモードの起動と低位メモリの 13 個: ローダの置き場・起動時のスタック・IVT の保護範囲・自動プレイの mailbox) は `sys/platform/pc98/platform_boot_layout.h` へ分けた (2026-11-18、設計 `docs/design/platform/pc98/platform_boot_layout.md`)。地図と生成ヘッダは分ける前と同じ中身。共通のソースが使わない名前はほかに 21 個あるが、memmap.h に残した: OS の配置から導く値 (鎖の最悪の配置・固定 paging の枠数・装置の窓の中の割り当てなど) と、対になる名前を共通のソースが使う物 (`MEM_BIOS_ROM_START`・`MEM_BOOTINFO_SIZE` など) で、機種だけの事実として切り出せない。

残件 (分離の構造の外、または PowerPC の機能の有効化):

| # | 残件 | 要る物 |
|---|---|---|
| 4 | exec のフック 14 本を、提供者が像に在る物から PowerPC で本物に (構造は「機能の有無を像が決める」形で済み。本物にするのは GUI・音・shlib などの PowerPC への移植) | PowerPC の機能の有効化ごとに QEMU の受入 |
| 5 | contract で残った、リンクの時の装置の名前 (`geforce_foreground_poll` など) を実行時の口に | 本線の HAL の段 |
| 6 | `C_COMMON_PC98_PENDING` の 44 本を、PowerPC の像の機能の組へ移す | PowerPC の機能の有効化ごと |
| 7 | KAPI の名前に装置が出る関数 | 設計から |
