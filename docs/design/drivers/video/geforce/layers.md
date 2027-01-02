# sys/dev/video/geforce/ — 層 1〜4 (土台・コマンド・2D・表示) の契約

> 状態: **現行 (2026-12-23)** — 出所: GF_FEAT1〜4・GF_STOP_REF・GF_GUARD_LIFETIME の各確定設計の契約を今のソースと照らして要約
ソース: `sys/dev/video/geforce/`

対象は GeForce 6200 (NV44A)。手本は MIT の nouveau c03c1a1 と xf86-video-nouveau で、手本の行は各ソースの頭の註にある。**関数ごとの細かい契約 (引数・誤り・所有) はヘッダの註が正**で、ここは層をまたぐ決まりだけを書く。
`GFX2_EXT_PAL_BLIT` は INDEX8 を RGB565・XRGB8888 へ縦横それぞれ 1〜10 倍の整数倍で描く。色の表は 3D の予約の枠 1020 に置く。初回と表が変わる時は前の描画と同じ FIFO に IFC を積み、完了を待って texture のキャッシュを掃いてから描く。

| 層 | 中身 | ヘッダ | 誤りの帯 |
|---|---|---|---|
| 1 | Bus Master・instmem・割り込み・エンジンの停止 | `foundation.h` | -101〜 |
| 2 | PFIFO のチャネル 1 本・push・DMA object・PGRAPH・fence | `command.h` | -201〜 |
| 3 | 塗り・写し・1bpp・IFC・M2MF・拡大 | `accel.h`・`accel_service.h` | -301〜 |
| 4 | モード・DDC・DPMS・カーソル・flip・保存と復元 | `display/api.h` | — |
| 5 | クロック・温度・ファン・電圧・tile・全体の保存 | `feature5.h` | — (設計は `docs/decisions/realhw/GF_FEAT5_DESIGN.md`、熱は GF_GUARD_THERM_DESIGN) |

256 色 (INDEX8) の拡大は、別々のカードのメモリの面の間で、元の幅と高さが 2〜1024・縦横とも 2〜10 倍の整数倍・最近点・鍵と柄なしの時だけ装置 (SIFM の AY8 → Y8) に頼む。ほかの倍率は CPU の道 (11 倍からは、装置に渡す開始位置の刻みが粗く、隣の番号を読む事がある)。登録の表では形式ごとに倍率を分けられないので、`gfx2_check_actual` で分かる。正しさと時間は、文字の画面で `gfxdiag stretch8` を打つと、全部の色の番号を含む絵で、2 倍の全面と、3〜10 倍をそれぞれ奇数の位置で切り取った物を照合する。

## 全部の層の決まり

- 前景 1 本だけが使う。割り込みと tick は登録せず、待ちと照会で装置の印を回収する。フェンス完了時も PGRAPH の障害を確認する。待ちの中から同じ入口へ入り直さない。
- 実体は `struct gf_production` の中に 1 つずつで、動かさない・写さない。instmem・予約・借用の node はアドレスでつながる。
- 下の層の負の rc はそのまま上へ返し、`last_rc` に残す。HAL の口では 0/-1 に直す。
- 期限は 1 つの操作に絶対時刻 1 つ。進んでも延ばさない。比べる時は差の符号で見る。
- **reset と GET==PUT は完了の証拠にしない**。完了は fence (REFERENCE) だけ。途中まで投入した操作はやり直さない。
- 失敗して止められなかった資源は手放さない (次の停止か明示の recover で片付ける)。`revoked` は再起動まで戻らない。

## 起動と停止の順

- 起動: PCI の資源の確認 → Bus Master → devinit (最初の 1 回だけ) → 画面の状態の保存 (最初の 1 回だけ) → 層 1 → tile 12 枠をゼロに → 層 2 → 面の予約 → 層 3 → 検出 → モード → 受付を開く。順の実物は `display/service.c` の `gf4_service_start`。
- 資源の予約と部品の登録は、GeForce を表示に選んだ起動 (GFX=geforce、または auto で見つかった時) なら GUI の自動起動でも OS の起動時にする (ユーザー決定 U169。2026-11-02 の「決定８はGUIの起動時に」を改めた)。devinit は最初に画面を開く時に 1 回だけ。
- 停止 (`gf4_service_stop`): 受付を閉じる → 待ちの flip を収束 → 出力を OFF → 出力・CRTC を保存した値へ戻す → 窓を閉じて層 3 を終える → フォント → `gf2_stop` → `gf_display_quiesce` → tile を外す → 予約を返す。
- **停止・suspend で DPMS を ON に戻さない。カーソルを隠す処理も足さない** (どちらも手本に無い。ユーザー決定 2026-11-12)。戻すのは起動時に保存した値で、Ra266 ではそれが無信号。
- 保存をやり直さない。2 回目以降の開始では devinit が走らないので、取り直すと GUI のモードを「元の値」にしてしまう。
- 途中で失敗した停止は `cleanup_pending` が残り、再び入る事と部品の unload を断る。片付けは同じ停止をもう一度呼ぶ。
- エンジンの停止が確かめられた後だけ Bus Master を切り、staging と写像を返す。返せない DMA は `leak` に渡して再利用しない。

## VRAM と写像

- 置き場は `vram_layout.h` の 1 か所: 末尾に instmem の予約、その下に push 64 KiB、残りを面に使う。
- 面は予約の ID と世代で照合する (`gf_vram_match`)。範囲だけの一致では使わない。
- 窓 (view) と tile は予約を借りる (`gf_vram_borrow_get/put`)。借りられている予約の解放は `GF3_EBUSY`。
- 装置の写像は機種の口 `gfp_map` が返す番地を使う。PC-98 (`sys/platform/pc98/geforce/map.c`) は予約の後は `paging_device_map` で台帳に載せる (上限 64 件)。台帳に無い present なページは監査で落ちる。PowerMac の口は [GeForce の PowerMac の設計](../../../../decisions/ppc/GEFORCE_PPC_DESIGN.md) §3。
- tile の pitch は `max(1024, 2 の冪に切り下げた pitch/4)` の倍数、base は 64 KiB 整列。書き込みの途中で失敗した枠は UNKNOWN で、新旧の借用を両方持ったまま再利用しない。

## 投入

- 1 つの packet は `count+1` 語の連続を取ってから書く。count は 1〜2047、subchannel 0 は fence 専用、M2MF は 1。
- push の語は LE で書く。PUT を進める時は、未送出の域を `arch_dma_flush` → 同期 → push の先頭を LE で読んで posted write を流す → PUT の順。
- IFC の行は元のバイト順を保つよう LE で読み直してから書く。カーソルの画像の検査と書き込みも LE。
- 待たない画像の転送は `gf3_ifc_emit` だけを呼び、完了は HAL の fence で待つ。3D の断片プログラムの転送は、2D の書き込みと 3D の読み出しの間に fence を発行する。同期版の `gf3_ifc` は fence を待つ。
- 誤りは前景で見つける (`gf2_fault_check`)。最初の 1 件の状態を残して門を閉じ、層 2 を FAULT にする。直しと再投入はしない。`gf2_recover` は epoch を進め、前の object・fence は全部作り直す。
- PCI の staging は 64 KiB (普通の主記憶から連続で取る)。取れない時も VRAM の中の描画は続ける。

## 実機でしか分からない事

QEMU・NP21/W に GeForce は無い。合格した項目は閉鎖台帳、残りは持越し台帳の `GF-*` の行。Ra266 は GeForce の出力が本体のアナログ入力を経るので DDC は届かない見込み。
