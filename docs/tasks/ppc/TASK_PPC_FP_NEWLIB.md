# TASK_PPC_FP_NEWLIB — PowerPC 移植: ハードウェアの FPU とユーザーランドの newlib

> 上位: [TASK_PPC_SEP](TASK_PPC_SEP.md)

> 状態: **実装中 (2026-12-23)** — 実装の段 (波 A・B、N1〜N3、S) は全部 main。カーネルの SQLite も PowerPC の像で有効 (28960a384)。残りは T (全体の受入) だけで、中身は §4。今の約束は [arch/ppc](../../design/arch/ppc/README.md)。

## 0. ユーザー決定 (2026-11-16)
- 「sqlite ですが、newlibc が入ってないのでは？ newlibc に追加した x86 依存のアセンブラも移植して」。newlib は無改変で、x86 依存の asm に当たるのはカーネルの kstring_asm と sqlite_stack (本線の確認)。
- 他アーキのユーザーランドも newlib (POLICY_DEV §1、AC-LIBC-1)。同じ版・configure・無改変・同じ adapter の方式。
- 「カーネルに libgcc が入るのはまずいです。x86 に習ってください」。
- 「ppc は基本的に g3 以上が対象なので fpu があると思います」。PPC は判定せずハードウェアの FPU を使う。
- x86 は「fpu があるかを判定してからハードウェアの fpu を使う様に改修」(本線の段)。

## 1. 段
- 段の順: 波 A (宣言) → B (FP 実体・guard・結線・旗・監査) → N1 (nano の道具と帳簿) → N2 (CRT と配置) → N3 (USER の結線) → S (カーネルの SQLite の別 stack の口) → T (試験と受入)。
- 受入は QEMU 7450・7455。750 (G3) は USER と SQLite の TU の最終 ELF の静的監査だけ。G3 の起動対応は範囲外 (別の段、ユーザーに後で諮る)。
- 共通の場所 (sys/include/exec_arch.h・sdk/allocator/nano_inputs.json・tools/ci/build_cross_ppc.sh・sys/kern/sqlite_engine.c・sys/conf/features/sqlite.mk・lib/sqlite3/・旧検査登録) に触る段は、統合の枝に入れる前に本線に知らせる。x86 の生成物と nano の bytes は変えない。

## 3. 今の状態
| 段 | 状態 |
|---|---|
| 波 A・B (FPU の保存・復元・初期化、USER の MSR[FP]、0x800、旗と監査) | main (int-1117b、10680c11)。QEMU の受入 ppc_fp.py (旧版 b4213d5446e3) は 7450・7455 で正像 GREEN、変異 5 本が理由どおり RED |
| N1・N2 (nano の道具の PPC の分岐・帳簿の PPC の節・cross-ppc の記録・app.ld の小さいデータの節) | main (int-1117c、028023fa) |
| N3 (USER を newlib に結線、crt0 の _init と help) と PPC の KAPI の直し (sys/arch/ppc/kapi_call.c の caller と va_next) | main (133205ea、11-18)。以前は枝 wt/ppc-newlib。本線の統合の枝 int-1117e で CI の追従をしていた。ppc_newlib.py (旧版 e9a625727f26) は 7450・7455 で正像 GREEN、変異 3 本 RED (sbss はゲストで見えないので host の試験に任せた) |
| N3 の CI の追従 (リンクの閉包、halt-ee の目印) | main (a65d4e533)。halt-ee の RED の観測点は 11-20 に直した (d48b1b98d) |
| S (カーネルの SQLite の別スタックの .S と口) | main (S-b は 355541263)。専用 ELF の QEMU 7450・7455 で S1 GREEN・変異 2 本 RED |
- 受入で見つけて直した物: PPC の KAPI の kprintf が caller 未初期化と va_next 未実装で kill されていた (sys/arch/ppc/kapi_call.c)。RAM root の ISO は level 1 なので USER の bin の名前は 8.3。

## 4. T (全体の受入) の表

QEMU 7450・7455 で見る。済みの記録は 2026-11 の旧い検査の物で、作り直しの後の登録には無い。**残りは、今の main の像で F3・N1〜N3・S1・B1 をまとめて回し直す事** (F2 と F5 の起動直後のレジスタは、`fp_probe` を使う `ppc_sndl_exec` と週次の `ppc_gui_product` が見る。F1・F4 の専用の探針は消した。newlib は `klibc_test`・`heap_test`・`malloc_arena_test`・`crtexit` を使う)。

| ID | 見る事 | 記録 |
|---|---|---|
| F1 | USER の最初の浮動小数点の命令が通る | 済み (QEMU、変異 RED) |
| F2 | 32 本の FPR と FPSCR が、入れ子・切替の後も混ざらない | AltiVec のレジスタも含め、子の exec の後 (7450) と park・resume の後 (7400) が済み (QEMU、2026-12-31) |
| F3 | カーネルの FP 区間が USER の値を壊さない | host の試験だけ。ゲストは残り |
| F4 | USER の FP が落ちていたら専用の fault で止まり、再試行で回らない | 済み (QEMU、変異 RED) |
| F5 | 起動直後の FPR が 0、終了・fault の後の回収 | FPR と FD は済み。heap の物理ページは正常終了の分が済み (2026-12-31)、fault の分は台帳 PPC-NEWLIB-HEAP-RECLAIM |
| N1 | nano の帳簿が target の違いを断り、x86 の生成物が変わらない | main (028023fae)。T としての通しの記録は無い |
| N2 | `_init`・help・bss と小さいデータの配置 | 済み (QEMU。sbss は host) |
| N3 | `%f`・可変引数・malloc・ファイル・終了値・シェルの基本操作 | 済み (QEMU、変異 3 本 RED) |
| S1 | SQLite の callback の中と帰還後の SP・LR・レジスタ・canary | 済み (専用 ELF) |
| B1 | カーネルの像に FP・AltiVec の命令が混ざらない、大きさの上限 | リンク時の監査 (`tools/ppc/kboot_audit.py`) が毎回見る |
