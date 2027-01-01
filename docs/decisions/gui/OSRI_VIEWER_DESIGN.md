# .osri ビューアー (ユーザーアプリ) — 詳細設計

> 状態: **現行 (2026-12-22)** — 受入完了。カーネル・アプリとも main。A6 の実画面は実機 Ra266 (main 1a950e2) の CUI で `/boot/splash.osri` を表示し、ユーザーが確認した。 受入の記録: pc98emu 依頼 387・390 (main 189ce3a40 — 98 内蔵の CUI 10 項目、GUI の断り 3 構成 × 3 通り、PowerMac 7450・7455 の 11 項目)、Ra266 main 1a950e2 の CUI で splash の表示。

## 1. アプリ

アプリ（mkos32x --gfx --cui-only 付き）: osriview path [seconds] を検査（省略=30、指定=1..120）、不正ならusageで終了。

## 2. 表示時間

- PM決定は確定: 動的初期枠は既定30秒・引数で120秒まで。Esc以外の入力で締切max(現在の締切,最後のキーから30秒)、総表示時間の上限なし。更新ごとにE/n/原点を置き直す。Esc即取消、固定画像はEscまで無期限。

## 3. 公開契約

`int osri_show(const char *path, u32 duration_ms)` は main。表示経路・戻り値は [KAPI_SPEC §4-16](../../KAPI_SPEC.md) を参照。

## 4. 大きさの見積もり

| 対象 | 増分の概算（未ビルド・未実測） |
|---|---|
| アプリ | C 80〜150行、固有text/rodata 2〜6KiB、スタック/小バッファ4〜8KiB。CRT込み.binは別途測定。 |

## 5. アプリと受入

| ファイル（新規は+、宣言は対応.h） | 1ファイルの責務 |
|---|---|
| +`userland/cmds/osriview.c` | 引数、KAPI呼出、結果表示のみ。 |

NP21/W と Ra266 の 31k/24k で表示・入力・時間を確かめ、同期モードごとに記録する。

| 受入 | 確かめ方 |
|---|---|
| A6 実画面 | 既定画像・静止画像・繰返し起動と、Esc で終わること・キーで延長されることを確かめる。 |

## 6. osriview が全画面を取得して返す

### 案 K の確定（2026-12-20、U82）

決定原文「CUI の osriview が BUILTIN を全画面で取得する。98 の実ラスタを維持し、PowerMac の行変換と待機を共通入口へ移す。」「所有者以外は BUSY。画面の復帰は leave が担う。」
O-4「画面の戻しは osriview の gfx2_display_leave (shutdown_display → display_provider_console_return → fbcon_retarget → redraw) が全部描き直す。」

- 共通の gfx_osri_view は sink によらず、未開始・再生中・非所有・serial gate・マウント・PCM 競合を BUSY とする。backend、CLIENT、対応形式・寸法・転送口の不足は読込前に NOSYS。
- CLIENT → DISPLAY の順で CPU 書込みを開始し、逆順に返す。開始 tick は読込前に採る。画像 51,110 B と必要な一時面は全出口で解放、確保失敗は NOSPC。
- PLANAR4 は拘束中なら BUSY。640×400、pitch 80 の借用面で読込成功時だけ実ラスタの osri_show を呼ぶ。失敗を含め 4 面と両 dirty 件数をクリアする。
- PACKED8 は幅 640 以上、高さ 400 以上、pitch は幅以上。128,000 B の一時 4 面から、初期 16 色と行頭の全イベントを記録順に適用する。RGB444 の各成分を 17 倍し、論理 256 色との二乗距離が最小の先頭番号を CLIENT の pitch に従い書く。左上 640×400 を一度だけ通常転送する。origin と保護行は通常どおりで PowerMac の帯の上 64 行は隠れてよい。専用の退避・消去・復元は行わない。PC-98 の外部画面は受入対象外。
- 動画は読込と変換も含め、転送直前・直後に期限以上なら AGAIN（転送 0 回・1 回）。tick 差をマイクロ秒で 64 bit 累積する。STOP を確認し、1 周最大 32 件の入力を処理してから期限を判定する。Esc・STOP は取消、離鍵は消費のみ、押鍵は §2 の延長、満了なら DONE。固定画は取消まで待つ。待機は idle_wait_step、CUI の peek は PC-98 のみ。
- dispprb osri も BUILTIN 取得中に表示と引数検査を行い、失敗・NOSYS を含め leave 後に報告・採取待ちに進む。旧マーカー復元は求めない。固定画の診断は従来の draw_enter と close を使う。

### 共通の呼出順
- `userland/rust/hello_gfx/src/lib.rs` の `main` と `userland/diag/gxfull.c` の `main` は gfx2_draw_enter(0)。
  osriview は描画用 GX を使わず `sdk/kapi.json` の `gfx2_display_enter / gfx2_display_leave` の既存の対を直接使う。
1. 引数検査は現状どおり。usage では取得しない。両機種とも別々の u32 変数を用意し、
   api->gfx2_display_enter(GFX2_ENTER_BUILTIN, &adapter, &gen) を一度呼ぶ。
   下位は 0。単なる 0 では現在の拡張ボードを引き継ぎ得る。2 は 200 行指定。
   根拠は `sdk/include/os32/os32_gfx2.h` の `GFX2_ENTER_BUILTIN`、`sys/hal/gfx/gfx_core.c` の `begin_display / inherit_draw / gfx_enter_for`。
   `sys/platform/pc98/platform_display_fallback.h` の `DISPLAY_BUILTIN_PREF` と`sys/platform/pc98/video/backend_pc98.c` の `pc98_modes / gfx_backend_pc98`
   から標準 400 行を選ぶ。`sys/platform/powermac/platform_display_fallback.h` の `DISPLAY_BUILTIN_PREF` は OF FB、
   `sys/platform/powermac/display_provider.c` の `display_provider_builtin_pref` で表示なしなら取得は NOSYS となる。
2. enter 失敗時は show も leave も呼ばず、取得のエラーを既存の結果処理へ渡す。
3. 成功時だけ api->osri_show(argv[1], seconds * 1000) の結果を保存し、完了・Esc・負値の
   すべてで api->gfx2_display_leave(adapter) を一度呼ぶ。返された番号を使う。
4. leave 後（98 CUI ではテキスト復帰後）にだけ結果を出す。leave の戻り値は捨て、show の値だけを使う。
   既存の result_message で負は stderr・終了 1、
   完了と取消は stdout・終了 0。取得失敗も同じ規則とする。

### 起動の制限
2026-12-20 のユーザー決定「GUIではosriviewはハードウェア的に厳しい。CUIか全画面でのみ」「GUI からの起動は対象外」。
両機種とも CUI のシェルからだけ全画面で表示する。gshell は CUI_ONLY を GFX より優先し、
Run... と端末からの起動を全画面の予約前に断る。文言は Run... なら gshell の文 (言語別。en「cui only: <名>」、ja「CUI 専用です: <名>」)、端末の sh からなら要求表を通るので sh の「sh: osriview.bin: launch failed (-9)」(userland/shell/sh_launch.inc、v86 と同じ前からの挙動)。GUI 端末に直に打った時は端末が自分で判定して「cui only: /bin/osriview.bin」(pc98emu 依頼 387 の観測、2026-12-20)。
先頭の語を開けず、スラッシュがなければ /bin/、/sbin/、/usr/bin/ の順で探す。
終端を含めて収まらない候補は飛ばし、最初に開けたファイルのヘッダで判定する。

### 試験と受入
- `tests/support/fixtures/osriview_result/cli.c` の `main` から製品 main を呼ぶ。開始済み・所有者を
  未開始／WM または開始済み／WM で初期化し、enter 成功だけで開始済み／本人にする。
  mode と出力先を検査し非ゼロの adapter を返す。show は未開始・非所有なら BUSY、
  leave は本人と番号を検査し取得を解除。結果出力も記録して順序と回数を照合する。
- tests/system/osriview_result.py で既存の全結果に enter → show → leave → 出力を要求。
  取得 BUSY は enter → エラー出力のみ、usage は表示操作ゼロ。
  変異は取得を飛ばして直接 show、show が負の時だけ leave を省く、結果の文言を leave の前に出す、の 3 本を落とす。
- A6 は NP21/W・Ra266 の 31k/24k ごとに CUI のシェルから起動する。
  既定画像・静止画像、キー延長・Esc、結果文言、元画面と入力の復帰、再起動成功を記録する。
- 両機種で Run... から起動すると「cui only: osriview.bin」(ja は「CUI 専用です: osriview.bin」)、GUI 端末の sh から起動すると「sh: osriview.bin: launch failed (-9)」、端末に直に打つと「cui only: /bin/osriview.bin」と断られ、画面は切り替わらず、GUI はそのまま使える。
