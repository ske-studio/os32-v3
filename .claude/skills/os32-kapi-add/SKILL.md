---
name: os32-kapi-add
description: OS32 の KernelAPI (KAPI) を追加・変更するときに使う。sdk/kapi.json への追記、再生成、版数の同期、clean ビルド、外部リポジトリの組み直しの申し送りまでを取りこぼさないための手順。KAPI に触らない通常のコード変更には使わない。
---

# KernelAPI の追加・変更

手順の正典は [KAPI_SPEC §3-1](../../../docs/KAPI_SPEC.md#3-1-kernelapi-関数の追加手順)、規則は `docs/CONSTRAINTS.md` の [ABI]。
ここには手順本文を複製しない — **迷ったら正典を読む**。このスキルは
「どこで落ちやすいか」と「終わったと言える条件」だけを持つ。

## 前提の確認

- 新しい KAPI の口ごとに検査か受入の項目を 1 つ設ける。既存には遡らない ([POLICY_DEV §6「試験のコードの方針」](../../../docs/POLICY_DEV.md#試験のコードの方針))。
- **OS32 はシングルタスク (前景 1 本・協調切替)**: KAPI の口・引数・表の大きさはシングルタスクに見合う物にする。複数の前景の同時呼び出し・悪意の呼び出し元を前提にした引数・権限・ロックを足さない (引数の明らかな誤りの確かめは残す、[POLICY_DEV](../../../docs/POLICY_DEV.md) §10)。

- **口の後ろの機能はカーネルに常駐させるか部品にするかを設計で決めてある** ([POLICY_DEV](../../../docs/POLICY_DEV.md) §1「KAPI の機能を足すときは、カーネルに常駐させるか部品にするかを設計で判断する」)。決めていなければ追加の前に設計に戻す。

- `sdk/kapi.json` が唯一の真実 ([ABI])。`os32_kapi_generated.h` / `kapi_generated.c` /
  `exec_kapi_init.inc` / `kapi_generated.rs` / `os32_kapi_slots.h` は**生成物**で、手編集しない。
- 追加は `api` 配列の末尾 ([ABI])。並べ替え・削除・引数の変更もしてよい (前の版との互換は考えない、U152)。その時は KAPI の版・ABI の世代・コミット本文の `KAPI-Break:` の行を同じ差分で直す (KAPI_SPEC §3-4)。
  既存スロットの意味を変えるのも同じ結果になる。
- §3-2 の前方互換を確認する。出力は先頭の size と呼び手の容量、入力は未知の旗と予約欄の拒否を確認する。0x08 と 0x0C のデータ欄は固定し、0x10 からの関数表の末尾に足す。

## 落ちやすいところ

- **版数は 2 か所**: `sdk/kapi.json` の `"version"` と
  `sdk/include/os32/os32_kapi_shared.h` の `KAPI_VERSION`。一致していないと検査 `kapi_sync` が落ちる (`python3 -B -m tests.infra.ci run --check kapi_sync`、KAPI_SPEC §3-5)。
- **再生成のあとに `git diff --stat` を見る。** 意図した追加以外の行が動いていたら、
  生成物を手で触ったか、kapi.json の既存部分を動かしている。
- **前の口の並び・引数・配置を変える時は 3 つを揃える** (足すだけなら末尾へ、版上げだけ)。検査 `kapi_abi` (KAPI_SPEC §3-4) が CI の明示した基点の口の並びと比べる。定義のハッシュを固定する試験は無い (足すだけなら直す値は無い)。前の口を変える・消す時は (U152、CONSTRAINTS [ABI])、KAPI の版上げ・ABI の世代・コミットの本文の `KAPI-Break: <対象の口・理由>` の行の 3 つを同じ差分に揃える (§3-4)。
- **レビュー済みの指紋を追従させる。** KAPI を変えると、試験が固定で持つ指紋 (HWDEV・FEP) が変わる。当たる検査は os32-touched-checks で差分から引く。
- **差分ビルドは無言で壊れる** ([ABI])。構造体が変わるので `make clean` → `make all`。PowerMac は `make ARCH=ppc PLATFORM=powermac all` (`PLATFORM=powermac` だけでは組めない)。両機種とも `make -j4 clean all` (PowerMac は `make -j4 ARCH=ppc PLATFORM=powermac clean all`) で、clean を終えてから all を組み直す。PowerMac に単独の `clean` は無い。
  古い `syscalls.o` が残ると `malloc` が全部 ENOMEM になる類の症状が出る ([CONSTRAINTS](../../../docs/CONSTRAINTS.md#abi-kernelapi))。
- **game の組み直しは PM の仕事** ([T2H_EXTERNAL_GATE](../../../docs/tasks/v3/T2H_EXTERNAL_GATE.md))。
  apps は通常の `make all` で組む。実装者は game を組み直さず、「KAPI を変えた」と PM に申し送るだけ。
- 関数ポインタでない値は `api` ではなく `data_fields`。ジェネレータは `= 0;` を出すだけなので、
  実際の代入を `sys/kern/exec/exec.c` の `exec_init()` に書く。書き忘れると呼び出し側で NULL を踏む。
- 新 API に依存するプログラムは `build/app.conf` の要求バージョンを上げる。上げ忘れると
  古いカーネルで動かして原因不明の失敗になる。`sdk/kapi.json` の `min_api` は全部のプログラムの下限で、
  版を上げても自動では付いて来ない。使うのが一部のアプリだけなら据え置き、crt・共有ライブラリ・
  シェルなど全体が使う口なら `min_api` もその版へ上げる。

## 完了条件と報告

生成・版更新・ビルド・関数表更新は [KAPI_SPEC §3-1](../../../docs/KAPI_SPEC.md#3-1-kernelapi-関数の追加手順)、
役別の検査条件は [ROLES §0「検査」](../../../docs/tasks/agents/ROLES.md#0-現行の体制) を参照する。
配備と呼出し確認は [run-os32](../run-os32/SKILL.md#配備と起動の注意) に従う ([V1])。
報告には追加したエントリとスロット、版数、担当した検査の結果、ゲストでの呼出し結果を含める。
未実施は未実施と書く ([V4])。
