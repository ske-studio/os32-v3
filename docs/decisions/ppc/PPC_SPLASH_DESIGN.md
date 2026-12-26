# PowerMac の起動ロゴの設計

> 出所: fable 起草、Opus・sol のレビュー、Opus の採否 (2026-12-22 確定、2026-12-23 にユーザー決定を反映)。往復の版は PM の作業置き場にあり、この文書が正。
>
> 状態: **現行 (2026-12-23)** — 段 1 と N5 の静止画 (§9)。段の状態は票 TASK_PPC_SPLASH が持つ。

前提: シングルタスク・協調切替、起きない場面の手当てなし (POLICY_DEV §10)、整数演算、両機種で UX/UI を揃える。KAPI は変えない。「推測」と書いた数字は測っていない。

## 1. 実物の確認

|#|前提|実物|扱い|
|---|---|---|---|
|F1|/boot/splash.osri を作る規則がある|assets/splash/splash.osri はリポジトリにある|両機種で同じ絵を必ず配布 (§9)|
|F2|osri の表示はこれから|PowerMac の osri は既に main (osriview、受入完了)|読込と最近色への変換を共用|
|F3|800×600|QEMU は 800×600、G4 の実機では 1920×1200 (行の長さ 2048 B) を観測。受けるのは 8 bpp だけ|位置は画面の大きさから計算|
|F5|票「arch_copy は byte のループ、copy の直しを先に」|画面への転送は 4 バイト単位になっている|先にする直しは無い|
|F6|PC-98 は絵を出して起動を続ける|PC-98 は止まって見せる (内蔵ロゴ 3 秒、絵は最長 8 秒、Esc で打ち切り)。絵は実ラスタで CPU が毎フレーム色を書く|再生は共通にしない|
|F7|画面が使えるようになってから shell までに初期化が並ぶ|画面の文字は root の後。LAN の固定 2 秒の待ちは root の後、文字の開始前|段 1 は順を変えない|
|F8|共通の道で中央に出る|変換は左上固定|面の先頭をずらして渡す (§3)|
|F9|RAM root に絵を置ける|置けない。名前は 8.3 まで (拡張子 4 文字は拒まれる)、LZ4 の枠も 1 MiB|HDD だけに入れる|
|F11|HDD には PC-98 と同じ配備の行で入る|入らない。その行は x86 の NORMAL.PKG 行き。PowerMac の cdinst は /cd0/PPC の BOOT.PKG と MINIMAL 系列 (MINIMAL.PKG、MINIMAL2.PKG) を読む|MINIMAL.PKG に直に足す (§4)|
|F12|起動の文字は画面に残る|PowerMac の kprintf は画面に出ず、シリアルと LAN に出る。致命トラップの理由も同じ|§2.3|

統合の判断 (POLICY_DEV §1): 同じ役目は PC-98 の boot_splash と両機種共通の osriview (案 K)。共通の 1 実装を使うのは**読込と変換**。「出す・消す」の 2 つの口も共通の層に置き、機種の名前を入れない。PC-98 の実ラスタの再生・絵の選択・復帰は今のまま。計画 (票、案 K、HDD 起動) と向きは同じ。

## 2. 段 1 の動き

### 2.1 時点
|順|していること|ロゴ|
|---|---|---|
|1|MPIC・時計、PCI、root、機種の設定、LAN の開始と固定 2 秒|無し|
|2|/host、loop、子の mount、画面の文字の開始 `pm_console_text_start()`|無し|
|3|文字の開始が成功した時だけ `boot_splash_begin()`。出してすぐ戻る|**出る**|
|4|USB、端末の登録、入力、SQLite、FEP、`pm_exec_boot`|出たまま|
|5|`shell_loop_run` の直前に `boot_splash_end()`|表示から 8 秒までの残りを待つ。Esc で打ち切って消せる|
|6|常駐シェル|文字|

- 起動中の画面の取得はこの時点で通る。USB の起動はポインタを描かない。文字の開始に失敗した時は、戻す先が無いので絵を出さない。

### 2.2 表示と消し方
- begin: /boot/user.osri、無ければ /boot/splash.osri を stat。**どちらも無ければ画面に触らず戻る**。あれば画面を取り、中央の 640×400 に変換して転送し、`[splash] <path> shown` を 1 行出して戻る。画面を取った時に全体が黒 (番号 0) で消えているので、周りの塗りは要らない。
- 出せない時 (8 bpp でない・640×400 より小さい・壊れたファイル・確保の失敗) は文字へ戻し、`[splash] <理由>: skipped` を 1 行出して起動を続ける。
- 転送成功時の tick を記録する。end では初期化を含めて `PLATFORM_SPLASH_IMAGE_TICKS` (8 秒) に達するまで `idle_wait_step()` で USB・LAN・ログを進め、`shutdown_display(gfx_is_started())` で文字へ戻す。時間を過ぎていればすぐ戻す。絵なし・転送失敗時は待たず、入力も読まない。
- 待ちの各回で端末の先頭を確認し、あれば 1 件読む。Esc だけが待ちを切る。文字へ戻した後は先頭に続く Esc だけを捨て、次のキーから先はシェルへ残す。

### 2.3 起動の記録
|記録|ロゴの間|
|---|---|
|kprintf (シリアル・LAN)|今と同じ。画面には元から出ない|
|画面の文字の升|保たれ、戻る時に全升を描き直す。この時点の中身は空|
|致命トラップ・停止の理由|今もシリアルと LAN だけに出る。ロゴの間も同じで、画面にはロゴが残る|
|LAN 端末・rshell の入力|変わらない|

## 3. 部品の境目
```c
/* sys/kern/gfx/osri/gfx_osri_view.h (共通)。osri_bake の前半を切り出す。osri_convert の本文は変えない。 */
/* path を読んで検査し、最近色で client の先頭から 640x400 に書く。転送はしない。 */
int gfx_osri_bake_pixels(const char *path, struct gfx_kernel_fb *client, struct OsriImage *image);
/* sys/kern/gfx/osri/gfx_osri_boot.h (共通、新規) */
void boot_splash_begin(void);
void boot_splash_end(void);
```
```c
/* ppc_kernel.c */
int text_rc = pm_console_text_start();
if (!text_rc) boot_splash_begin();
/* begin の順: stat → gfx_init → v1_bridge_begin → gfx_kernel_framebuffer → 形式と大きさの検査 →
 * 写しの fb.planes[0] += y0 * fb.pitch + x0 → gfx_osri_bake_pixels → present_rect(x0, y0, 640, 400) → v1_bridge_end */
```
- 書き込みと転送は `gfx_osri_view` と同じ `v1_bridge_begin/end` の対で囲む。

## 4. 絵
|項目|段 1|
|---|---|
|形式・名前|PC-98 と同じ .osri をそのまま。/boot/splash.osri、利用者の差し替えは /boot/user.osri が先|
|色|その時の 256 色の表への最近色。DAC には書かない (QEMU でも実機でも同じ絵)|
|位置|中央。x0 = ((幅 − 640) / 2) を 4 の倍数に切り下げ、y0 = (高さ − 400) / 2。800×600 は (80,100)、640×480 は (0,40)、1920×1200 は (640,400)。書き込み先は y0 × pitch + x0。拡大しない|
|縦横比|正方形の画素なので PC-98 より縦が約 17 % 低く見える。段 1 はそのまま (PM 決定)|
|大きさ|配布画像は 141,352 B (128,096 B + 色替え 1,657 件 × 8 B)、最大 179,168 B|

HDD へ入れる道:
- build/ppc-install-boot.mk: `SPLASH_OSRI ?= assets/splash/splash.osri`。`$(HD_PKG_LIST)` の依存と、引数の先頭の `--splash` に渡す。統合 CD の入れ子の make にはコマンド行で指定した差し替えを引き継ぐ。
- tools/ppc/install_packages.py: `--splash PATH` を受け、MINIMAL.PKG に `('/boot/splash.osri', path)` を足す。root.iso の目録の照合には混ぜない。cdinst の変更は要らない。
- tests/infra/ppc_install_media.py: 必ず MINIMAL.PKG の期待の一覧に /boot/splash.osri を足す。
- RAM root・FD 相当・第 1 段には入れない。

## 5. 大きさと時間
- 基点 488d2f74f と段 1 の計測コードなしの像を比較。常駐 .text は HDD の PRODUCT.ELF で 1,229,340 → 1,230,284 B、PPCKERN.ELF で 1,229,584 → 1,230,528 B (各 +944 B)。
- 製品の RAM root は LZ4 後 784,099 B のまま。MINIMAL.PKG は 87 → 88 項目、19,707,476 → 19,848,851 B (+141,375 B)。
- PC-98 のカーネルの目的ファイル 490 個のうち、ビルド日時を除く差は gfx_osri_view.o だけ。.text は 1,789 → 1,751 B (−38 B)。
- 表示を作る間だけ heap 179,110 B (osriview と同じ)。
- QEMU mac99 (7450、800×600、配布パッケージから組んだ HDD) で各 1 回、100 MHz の time base で begin は 48.51 ms、end は 22.37 ms。この計測は N5 の待ちを入れる前。実機での時間は未測定。

## 6. 段 2 以降 (分けと量だけ、推測)
|演出|静止画で足りるか|足す物|量|
|---|---|---|---|
|前半の絵 (ユーザーの StarPort のデスクトップ)|足りる|無し|絵 +130〜180 KB (HDD だけ)|
|「あれ？」の崩れ|足りない|面の 4 バイトの中を帯ごとに入れ替えて転送|約 40 行|
|OF 風の文字 (実際の device tree の名前)|足りない|起動時に名前を控える + 字形を描く|約 80 行|
|4 本の帯でロゴ|絵は段 1 の物|帯ごとの転送|約 40 行|
|銀の地 + 半透明のロゴ|足りる|無し (絵の側で作る)|0 行|
|最後のフェード 0.5〜1 秒|足りない|色表か焼き直しで暗くする|約 40 行|
|進め方|—|時刻で場面を選ぶ表 + 待ちの中から 1 コマ進める口|約 60 行|

|段|中身|量|
|---|---|---|
|2a|L0 で root は LAN より先になった。文字とロゴも LAN の 2 秒待ちの前へ移す案|製品 約 30 行、検査の直し多め|
|2b|前半の絵 → ロゴの 2 場面とフェード|約 110 行|
|2c|崩れ・OF 風の文字・4 本の帯|約 160 行|
|3 (本線)|PC-98 の側を共通の口へ寄せるか|本線が見積もる|

段 2 に入る前にユーザーへ: 前半の絵の意匠 (窓の 3 色の丸ボタンなど、票 §2)。

## 7. 変更一覧 (段 1)
|ファイル|役目|
|---|---|
|sys/kern/gfx/osri/gfx_osri_boot.c・.h|絵の選択・中央表示・8 秒の期限と Esc・復帰|
|sys/kern/gfx/osri/gfx_osri_view.c・.h|読込と変換を切り出す|
|sys/platform/powermac/ppc_kernel.c|文字の開始後とシェルの直前に呼ぶ|
|Makefile、build/platform/powermac.mk、build/sources/ownership.mk、build/ppc-install-boot.mk|常駐シェルの像に組み入れ、絵を導入媒体へ渡す|
|tools/ppc/install_packages.py、tests/infra/ppc_install_media.py|MINIMAL.PKG への収録と照合|
|gfx2_of_session、ppc_hdd_install_7450、registry|§8 の試験|

## 8. 受入と試験
|#|受入 (電源を入れてシェルまで)|見る物|
|---|---|---|
|A1|絵を入れた HDD 導入の像で起動 (既存の ppc_hdd_install_7450 に足す。試験が作る縞の絵、200 行目で白から赤への色替え 1 件つき)|HDD に絵が在る。`[splash] … shown` の行で画面を写し、(80,100) からの縞と色替えが合う|
|A2|A1 の撮影と USB 鍵盤の登録後に Esc|shown から 7 秒未満でシェルを読み込む (自然に消えるのは 8 秒)。文字の画面に戻り (文字の下にロゴが残らない)、プロンプトが出る。`[sqlite]` などの行はシリアルに欠けず出る|
|A3|配布の絵で HDD 起動し入力しない|表示から約 8 秒で消えてプロンプトが出る|
|A4|絵の無い像 (RAM root の ppc_boot)|`[splash]` の行が出ず、画面の切替が無い|
|A5|LAN・シリアルの記録|A1 と A4 で絵の前後の行が欠けず同じ順|
|A6|実機 G4|画面の中央に出て文字へ戻る。QEMU を通した後に実機ノートへ|
|A7|PC-98|起動ロゴと osriview の振る舞いが同じ。N5 では表示時間の定数値とカーネルのバイトが変わらない|

- host (gfx2_of_session): 中央の画素 / 壊れた絵で文字へ戻る / 絵なしで画面に触らない。偽時計で初期化 2 秒と通常キーを含めて 8 秒、Esc なら即復帰し後続の通常キーを残す。破損・絵なしは待たない。
- 変異: 先頭位置の pitch を幅に変える → 中央の画素 / end で表示中に戻らず抜ける → 文字復帰 / 表示開始を無視 → 期限 / Esc を無視 → 即復帰。
- 触る検査: gfx2_of_session (変異 gfx2_of_osri_pitch の目印はそのまま)・gfx2_pc98_pixels・osriview_result・ppc_common_compile・ppc_install_media・src_owner・build_sources・層の検査、週次の ppc_palette_dac・ppc_boot 系・ppc_hdd_install_7450/7400・ppc_product_rshell・ppc_media_build (6 構成)。
- 段の分け: 段 1 は 1 段 (1 日)。

## 9. 決定 (ユーザー 2026-12-23)
- **起動の絵を両機種の配布に最初から入れる**:「OK」。PC-98 の側 (assets/splash/ に実物を置いて git に入れる、起動の待ちを見る検査の確認) は本線が進める。PowerMac は main に入った同じファイルを使う。
- 「起動ロゴは音の後」の決定を受け、段 1 の実装を開始。演出は段 2 以降。
