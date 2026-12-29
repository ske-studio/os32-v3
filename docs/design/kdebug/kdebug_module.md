# sys/kern/kdebug/kdebug_module.c — 設計
> 状態: **現行 (2026-10-31)** — 出所: VER_INFO_DESIGN・HWDEV_CORE_API・HWDEV_DESIGN (D1 で移した)
ソース: `sys/kern/kdebug/kdebug_module.c`

kdebug_state_name()
state<0 / 配列上限以上→UNKNOWN
13〜16 は RECORD_FULL/BAD_DEPENDENCY/BUSY/QUARANTINED になる。

既存 19 口の順序は維持。

- kdebug の import の番号は機種ごとに詰めて振る (`tools/gen_kdebug_imports.py` の `import_rows`)。常駐側と部品を同時に再生成し、ops 版と契約 CRC を合わせる。

KDEBUG=1 のみロード、PAIR は kernel 像 CRC。
任意の装置部品を自動発見・交換する仕組みはない

版と口は `tools/module_schema.py` が持つ (08_build §8-2)。

## 読み込みと公開 (`kdebug_load`)

> 出所: TASK_DBGREF (§3-1・§3-4・§3-7) の契約を今のソースと照らして要約 (2026-11-18)

ソース: `sys/kern/kdebug/kdebug_module.c` (`kdebug_load`・`kdebug_start`)・`sys/platform/pc98/kdebug/kdebug_main.c` (`kdebug_init`)・`sys/kern/module/kdebug_call.c` (`kdebug_call`・`kdebug_state_name`)。読み込みの共通の手順は `sys/kern/module/module_runtime.c` (`docs/design/kernel/module/module_runtime.md`)、形式と拒否の条件は `docs/08_build.md` §8-2「起動時に読む部品の形式 (KMOD v1)」。

- `system.cfg` の `KDEBUG` が **1 のときだけ** `/boot/kdebug.bin` を読む。0 やそれ以外の値なら開かず、owner も取らず、状態は OFF (0)。読むのは 1 回だけで、試みると `kdebug.open_count` が 1 になる。
- 期待する ID・KAPI 版・layout 世代・`KDEBUG_ABI_GEN`・`KDEBUG_OPS_VERSION`・import の件数・本体の Image CRC (`boot_common_get` の `image_crc` / `image_valid`) は **本体の側** から渡す (像の自己申告で決めない)。
- 失敗は起動を止めない。`kdebug.state` に理由 (`kdebug_state_name` の名前: NOT_FOUND・BAD_HEADER・PAIR_MISMATCH・NO_IMAGE_CRC・ABI_MISMATCH・NO_PAGES・SHORT_READ・BAD_CRC・INIT_FAILED・RELOC_INVALID・IMPORT_INVALID・…) を残し、`[kdebug] rejected: <名前>` を 1 行出す。口の表 `kdebug.ops` は全部 NULL のまま。
- 成功したら公開表を `kdebug.ops` に写し、最後に `state = RUNNING` にする。本体の起動中の自己試験の呼び出しは `kdebug.state == KDEBUG_RUNNING` を条件にする (口が非 NULL かでは決めない)。
- KAPI `kdebug_call` は `dbg_call` の口が NULL なら `OS32_ERR_NOSYS`。

### 入力と表示の計測

PC-98 は `make kernel-tick-probe`、PowerMac は `make ARCH=ppc PLATFORM=powermac INPUT_MEASURE_DIAG_BUILD=1 FEATURE_KDEBUG=1 all` で診断像を組む。PC-98 の既存の描画トレース像でも描画統計を採る。診断像のカーネルと対応部品を一緒に配備し、書込み可能な root で `kdebug on` を実行して再起動する。`kdebug` は両機種で設定と現在の状態を表示する。

診断像は初期化時から記録し、RUNNING の公開後に `gfx_stats`、PC-98 の `kbd_diag` と `kbd_diag_log` で読み出せる。製品像と診断停止時には、有効な照会に `OS32_ERR_NOSYS` が返る。PowerMac の入力 provider は両像で同じ未提供の理由を返す。commits も診断像だけが数え、描画の完了・再試行は両像とも `present_rect` の戻り値で判定する ([gfx_hal](../include/gfx_hal.md))。

### 部品の `init` の契約

`kdebug_init(candidate)` は **候補表に自分の `kdebug_ops` を写して 0 を返すだけ**。import を 1 つも呼ばず、割当・登録・装置の操作をしない。だから init が失敗しても、ローダの回収 (owner 単位) だけで元に戻る。ローダは init の戻りが 0 で、候補表が像の export 表と一致したときだけ公開する。

検査: `make check-kdebug-init-host` (`test_kdebug_init.py (旧版 f63933516995)`)。実物の `kdebug_main.c` の init を ILP32 で呼んで候補表と import 呼び出し 0 を見る。実物の `kdebug_module.c`・`module_runtime.c`・`module_image.c` と実際に組んだ部品で、OFF・他の設定値・RUNNING・open / stat / ヘッダ読み / owner / 確保 / 本体読みの失敗・`image_valid` 0・ヘッダ / 対 / ABI / CRC / reloc / import / export の拒否・init の失敗を通す (import はすべて数える罠に結ぶ)。拒否と OFF の像は init の先頭を UD2 にして、init が呼ばれないことを見る。

## 協調 I/O と時計の計測

PC-98 の TICK_PROBE_BUILD=1、PowerMac の INPUT_MEASURE_DIAG_BUILD=1 かつ FEATURE_KDEBUG=1 で、dispatcher の callback 数・経過 count・時計失敗と、親子 syscall をまたがない最外区間の最大値を記録する。時計は直前の成功値より小さい標本だけを数える。PC-98 の splash raster 診断像も SPLR 区間の逆行回数を記録する。製品ではこの記録を外し、既存の PC-98 clamp getter は 0 を返す。両構成で単調時計、失敗時の出力、dispatcher の戻り値・再予約・公平枠は同じ。互換 callback 後の最後の時計照合が失敗した回は公平枠を進めない。

## PC-98 HDD の SLACK 自己試験

post-exec で対の kdebug 部品が `/etc/kdebug-weekly` を一度 stat する。未発見なら通常、空の通常ファイルなら週次を選ぶ。その他の結果は自己試験失敗。空でない SLACK の通常試験は先頭 PFN の取得・返却、または既存 owner での再取得拒否を確かめ、owner と空き数を復元して 1 件を計上する。週次は続けて全頁を巡回する。空なら両端を記録し、逆転は失敗とする。

製品像の同一性の範囲は `KDEBUG=0` の起動経路、常駐カーネル像、起動 FD とする。
同梱する `kdebug.bin` と、そのハッシュに結び付く `hwdev.mod` の差は MINIMAL.PKG とインストール ISO に反映される。

受入は当該配布物の kernel.map の resident 終端と SLACK 上限 ASSERT の配置式から、下端を含み上端を含まない PFN の組を求める。短縮行の両端と試した PFN、週次の全頁行の両端をそれぞれ照合する。全頁では free + busy が期待頁数、taken が free、fail が 0。空範囲の省略は map の両端が同一の場合だけ認める。通常では全頁行があれば失敗とする。

pc98emu は対象 main の checkout から、`pc98min.sh` の FD 導入と 14 項目を終えた HDD が稼働中の状態で次を一度呼ぶ。その段で選んだ配布物の展開ディレクトリと枠の API URL を渡し、終了値をその週の STATUS に含める。出力先は毎回新規とする。

```sh
tools/ops/kselftest_weekly.sh "$artifact_dir" "$np21w_api" "$weekly_dir/slack"
```

この入口は枠を停止して導入済み HDD を複製し、配布物とのカーネル一致を照合する。複製に同じ配布物の診断部品と週次の印を入れて CUI で一度起動する。単独では `tools/ops/kselftest_weekly.sh "$weekly_dir/slack" "$slot_ini"` が検証済み配布物を取得し、パッケージから使い捨て HDD を作る。

文書差分だけなら `ci_fetch.sh --media-ancestor` の規則で祖先の媒体を選び、対象 main と実際の媒体の両 SHA を `source.json` と成功時の `result.json` に残す。診断には map と診断部品を含む配布物が要る。シェル到達時に累積カウンタを読み、観測途中の失敗でも停止後に boot.log の回収を試み、原因を `failure.txt` に残す。SHA・Image CRC・HDD loader・対の部品の RUNNING・SERVICES_READY public=1、成功数正・失敗数ゼロ・監査 skip ゼロが合格条件。boot.log、カウンタ、媒体の map・kernel・kdebug.bin、BUILD_INFO・SHA256SUMS と判定を一組に残す。

PM の初回予行は同一配布物に対し次を normal と weekly で各一回実行する。基準配置 232 頁の場合、第1段の通常 283 件は試算で、受入では各起動の実測を記録する。SLACK の境界、RAM 登録・予約・割当を変えた候補では、取り込み前に weekly の成功も要る。

```sh
python3 -B tools/ops/kselftest_hdd.py --artifact "$art" --sha "$sha" \
    --ini "$ini" --mode "$mode" --out "$evidence/$mode"
```

## PC-98 週次ホストの自己試験

- `kernel_primitives` は製品の i386 ASM と C で、0 長・端数・非整列のメモリ操作、重なりのある移動、符号なしバイト比較、文字列の切詰めと NUL 終端、10/16 進変換の長さと内容を確認する。専用 KHeap では 8 バイト整列、範囲外の要求の拒否、解放後の再利用・再結合、不正解放後にも全域を再利用できることを確認する。
- `kernel_print` は PC-98 の kprintf を記録用コンソールにつなぐ。不完全な修飾は NUL で出力を終え、末尾の % と %% はそれぞれ % を一字出し、未知の指定子は指定子の文字を出す。PC/AT の前景色を可視の PC-98 色に直し、黒は白、既存の PC-98 色は表示ビットを立てる。
- `boot_records` は人工の loader 情報で幾何・イメージ欄を復元し、主部のチェック語・ドライブの和・イメージのチェック語が壊れた場合の判定を確認する。起動ログは改行で終わるヘッダ、渡した本文、保持・破棄バイト数の末尾行をこの順に合成する。毎回の起動では loader 情報の採取・低位 magic の消去・有効な幾何とイメージ記録、ログ収集中・本文ありを確認する。

## LAN の転送中の応答を測る

PC-98 は `make TICK_PROBE_BUILD=1 all`、PowerMac は
`make ARCH=ppc PLATFORM=powermac INPUT_MEASURE_DIAG_BUILD=1 FEATURE_KDEBUG=1 all`
で測定用のカーネルとシェルを組み合わせる。カーネルだけの更新ではシェルに測定命令は入らない。
配備にもビルドと同じ変数を付け、製品へ戻す時は測定用の変数なしで先に `make all` (PowerMac は `make ARCH=ppc PLATFORM=powermac all`) を行う。

[転送測定](../net/README.md#lan-の転送測定) のコマンドに `--stim rshell` または
`--stim gshell` を付ける。対象のシェルの LAN 制御を有効にし、legacy では常駐の
`/host` を使う。`--port` との併用はできない。

測定像だけが LAN 内部命令 `lanstim begin` で試行を開始し、前景で最大 32 KiB ずつ進める。
ホストは毎秒 20 回、rshell には `lanstim echo`、gshell には `lanstim present` を送る。
gshell はタスクバー右端の 64×16 に連番を描き、VRAM への転送成功後に応答する。
重なる時計は次の再描画で戻る。終了後は `lanstim result` で個票を回収する。
モード変更や終了時には開いたファイルを閉じ、測定状態を破棄する。
