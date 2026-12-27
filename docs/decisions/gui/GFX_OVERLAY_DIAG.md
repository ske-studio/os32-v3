# gfxdiag overlay — 動画の重ね合わせを目で確かめる診断

> 状態: **実装済み、画面の確かめはまだ** (2026-12-28)。

前提: POLICY_DEV §10 (シングルタスク、前の版との互換は考えない、機種の間で UX を揃える、診断には時間切れ、新しい検査は足さない)。KAPI は増やさない。浮動小数点は使わない。
略号: V/ = sys/hal/gfx/v2、U/ = userland/lib/gfx/v2、R/ = sys/dev/video/rage128。親は [GFX3D_DESIGN](GFX3D_DESIGN.md) の §4.4 と §8 の項 6。

## 1. 結論
1. `gfxdiag` に項目 **`overlay`** を 1 つ足す。OVERLAY_SET・OFF を呼ぶ最初のプログラムになる。綴り・文・場面は全機種で同じ。
2. 動く状態は、今の `video`・`scroll`・`3d` と同じ全画面 (§3)。入口の条件は今のコードで通る。入口は直さない。
3. 機種の表は、層が出せる形式と拡大を 2 つの欄で持つ (§6)。1 つの欄では、Rage 128 の I420・YV12 が「層は無い」と答え、道の名が `blit` と出る。
4. 機械が見るのは、戻り値と、`check` = 1 の答えが使える道である事だけ。絵が正しいかは人が見る (§5)。

## 2. 入口と出す文
- 入力: `gfxdiag overlay [-t 秒]`。ほかの引数は今の Usage の行を出して 2。Usage の一覧には `video` の次に `overlay` を足す。
- 出す行 (この順。全機種で同じ形):
  ```
  gfxdiag overlay driver=<名> fmt=yuy2 route=<layer|blit|cpu>
  gfxdiag overlay driver=<名> fmt=yv12 route=<layer|blit|cpu>
  gfxdiag overlay driver=<名> fmt=i420 route=<layer|blit|cpu>
  gfxdiag overlay driver=<名> fmt=nv12 route=<layer|blit|cpu>
  gfxdiag overlay OK                         (終了 0)
  gfxdiag overlay FAIL <段> rc=<値>          (終了 1。route の行は取れた分だけ先に出す)
  ```
- `route` の決め方は親の §8 項 6 のまま。ただし能力は形式ごとの番号で聞く: 場面 1〜4 の SET を `check` = 1 で呼んだ答えが HOW_SW → `cpu`。HOW_HW で `gfx2_ext_caps(GFX2_VIDEO_CAP(4, 形式, NEAREST))` の `hw` = 1 → `layer`、`hw` = 0 → `blit`。`route` は照会した時の答えで、実行した道の保証ではない (層の用意に失敗した時や、ソフトのカーソルと重なる間は CPU に替わる)。
- `<段>` は失敗した所の名: `enter`・`adapter`・`screen`・`palette`・`caps`・`create`・`fill`・`draw`・`check`・場面の名 (SET・OFF の失敗)・`cursor`・`free`・`close`。呼ぶ直前に `stage` へ入れる。最初に失敗した段と番号だけを残し、片付けの失敗は `rc` = 0 の時だけ記録する。行は `close` の後に、取れた route の行 → OK か FAIL の順で出す。
- 待ち: 場面 8 のほかは、場面ごとに `diag_wait_key(api, 秒)`。キーでも時間切れでも次の場面へ進む (リモートだけで最後まで回る)。既定は今の `DIAG_SECONDS`。
- 片付け (成功も失敗も同じ 1 本): OFF → カーソルを隠す → カーソルの面を返す → 作れたこまを逆順に返す → 今の `main` の `gfx2_draw_close`。前の画面 (文字の画面・GUI) に戻る。

## 3. 動く状態 (コードを追った結果)
`gfxdiag` は `gfx2_draw_enter(0)` で画面の持ち主になる。文字の画面のシェルからは `start_cui`、GUI の端末からは子の画面 (`gfx2_session_start`) で、どちらも全画面。SET は次の順で通る。
1. U/extended.c `gfx2_draw_extended(g, NULL, NULL, NULL, &set.h)`: 断るのは `gx_exclusive` (PC-98 の `pc98_display` を開いた時だけ `g->pc98` が入る) と、面を渡した時・大きさの違い。`gfxdiag` は `pc98_display` を開かないので通る。`check` = 0 なら `gx_sync`、次に `GX_CALL(extended)` で KAPI の `gfx2_extended`。
2. V/extended.c `gfx2_extended_for` → V/overlay.c `gfx2_overlay_command`: `display_busy(0)` (同じく PC-98 の排他だけ)、`attached`、`app_id == gfx_screen_owner()` と `DISPLAY_V1_PRESENT_OK()`。この 2 つは V/display.c の `context` (present・カーソル) と同じ条件なので、今の `gfxdiag display` が通る状態なら通る。PowerMac で Rage 128 が画面を引き取った後も、`display_provider_set_fallback` で後端が替わるので `display_provider_present_ok` は通る。
3. `binding.layers` は `gfx2_bind_draw` が必ず作る (`layer_head_new`)。無い時だけ NOSYS。
4. `set_video` → `overlay_route`: Rage 128 は `r128_overlay_check` が HW (こまが VRAM で、番地と pitch が 16・32 の倍数の時)。GeForce は `overlay_blit_check` (こまは NV12 で VRAM、画面は RGB565 以上の時だけ。8 bit の画面は CPU の道)。Trident は `layer_io.check` が動画に SW を返し、Cirrus・PEGC・平面・of_fb は層の表が無いので、CPU の道。
- GUI の窓の中のアプリには SET の口が無い (WM の表の `wm_extended` は gshell 自身の呼び出し)。窓の中は対象にしない。
- こまの置き場は形式ごとに決める: `gfx2_ext_caps(GFX2_VIDEO_CAP(4, 形式, NEAREST))` の `now_hw` = 1 なら VRAM、違えば SYSMEM。中身も `gfxdiag mpeg` の `mpeg_planes` と同じに `kapi->gfx2_lock` で書く (置き場に依らない書き方を 1 つにする)。

## 4. 絵と場面
**こま**: 160×120。色は BT.601 の値で直に書く (Y,U,V)。重なった所の優先は 枠 > 黒い棒 > 斜線 > 3 色。静止の場面は k = 0。
- 縦の 3 本 (境は x = 54 と 108): 左が赤 (81,90,240)、中が緑 (145,54,34)、右が青 (41,240,110)。U と V が入れ替わると赤と青が入れ替わる。
- 枠 4 画素: 上と左が白 (235,128,128)、下が黄 (210,16,146)、右が水色 (170,166,16)。縦・横のずれと回り込みが、辺の色で分かる。
- 斜めの白い線: `x * 120 / 160 == y` の画素 (幅 2)。pitch の違いは線が折れる。線の薄い色のにじみは、色を 2×2 で持つ形式では正常。
- 黒い縦の棒 (16,128,128): 幅 8、左端は `8 + (k * 8) % 136` (k = こまの番号)。裂けは棒の途中の段で分かる。右端まで行くと左端から出直す。途中では戻らない。
- I420・YV12・NV12 の色は 2×2 の左上の画素から取る。YUY2 は偶数の画素から。YV12 は平面 1 が V、平面 2 が U。NV12 は平面 1 に U・V の順で交互。
**裏 (DRAW)**: 16 行ごとに 2 色 (暗い青・灰) の横縞を画面いっぱいに塗って present。色は `video` と同じ 16 色の表を先に入れ、ARGB で塗る。見出しは `(168, 0)` から 1 行 (場面の番号・名前・見えるはずの物を ASCII で 58 字まで)。
**こまは 5 枚**: YUY2・YV12・I420・NV12 と、M の 2 枚目。**M** = I420・NV12 の順で、形式ごとの `now_hw` = 1 の最初の形式。無ければ I420。

| # | 名 | 形式 | 箱 | 拡大 | 鍵 | 目で見る事 |
|---|---|---|---|---|---|---|
| 1 | `yuy2` | YUY2 | 中央 160×120 | NEAREST | 無 | 左から赤・緑・青。上と左が白、下が黄、右が水色。斜めの線が 1 本 |
| 2 | `yv12` | YV12 | 同じ (OFF をはさまない) | NEAREST | 無 | 1 と同じ絵。赤と青が入れ替わらない |
| 3 | `i420` | I420 | 同じ | NEAREST | 無 | 1 と同じ絵 |
| 4 | `nv12` | NV12 | 同じ | NEAREST | 無 | 1 と同じ絵 |
| 5 | `edge-tl` | M | (−160, −120, 320, 240) | BILINEAR | 無 | 左上の隅に絵の右下 1/4 (緑と青、下が黄、右が水色)。反対の端に何も出ない |
| 6 | `edge-br` | M | (W−160, H−120, 320, 240) | BILINEAR | 無 | 右下の隅に絵の左上 1/4 (赤と緑、上と左が白、左寄りに黒い棒) |
| 7 | `key` | M | 中央 320×240 | BILINEAR | 有 | 4 辺が全部見え、紫が無い。後から描いた黒い帯と文字 `KEY` が動画の上に出る |
| 8 | `motion` | M の 2 枚 | 中央 160×120 | NEAREST | 無 | 棒が右へ進み、折れない。カーソルが動画の上に出て、跡が残らない |
| 9 | `off` | — | — | — | — | 縞だけ。動画の残りが無い |

道の見込み (`route` の行は場面 1〜4 の 4 行):

| 機械 | YUY2・YV12・I420 | NV12 | 場面 5〜8 |
|---|---|---|---|
| NP21/W (標準・PEGC・Cirrus)、of_fb、Trident | cpu | cpu | cpu |
| GeForce (16・32 bit の画面) | cpu | blit | blit |
| Rage 128 | layer | cpu | layer |

**場面の決まり**
- 場面 1〜7 は、形式・箱・拡大・鍵の表で回す。SET・OFF の `h` には code と bytes を入れ、`src` はこまの全部、`head` は 0、使わない平面は 0。
- 場面 7: 先に裏の箱を紫 (0xff00ff) で塗って present → SET → 箱の中央へ幅 16 の黒い縦帯と `KEY` を描き、その矩形だけ present。鍵の値は、紫を塗った裏の 1 画素を `u8[4]` (0 で初期化) に `gfx2_draw_get` し、下位の byte から組む (u32 へ直に読むと PowerPC で並びが違う)。
- 場面 7 → 8: 箱を縞に塗り直して present してから、等倍・鍵なしの SET。場面 9 は OFF だけ。
- こまの交代: 出しているこまの lock は BUSY になる。場面 5〜7 は M の 1 枚目を出す。場面 8 は「出していない方に書く → 全部 unlock → SET → 0 なら入れ替える」。
- カーソル: 32×32 の ARGB8888、`GX_USAGE_CPU` (GeForce の装置のカーソルは 32 か 64 の正方形、Rage 128 は不透明の 2 色まで)。全体を 0xff000000、内側 28×28 を 0xffffffff で `gfx2_draw_fill`。image → 箱の外へ move → show → 移動 → 隠す。
- 場面 8 の時間: tick で測り、1 秒 30 枚まで、間は `sys_yield`。前半は「2 秒以上、かつ 5 枚以上」で終え、枚数を n とする。後半は同じ n 枚で、カーソルを i/(n−1) の位置に置き、箱の左上の外から右下の外へ通す。速い機械は約 4 秒、遅い機械も計 10 枚で終わる。待ちは置かない。
- `layer` の時に棒が折れたら不合格。`blit`・`cpu` は帰線を待たないので、一瞬の段は正常。

## 5. 機械が見る所と、人が見る所
**機械 (違えば FAIL)**: 全部の呼び出しの戻り値と、場面 1〜4 の `check` = 1 の答え。HOW_SW・HOW_HW だけを成功とし、0 は 1 に替えて `FAIL check rc=1`、負の値はそのまま。lock できた平面は必ず unlock し、その戻り値も見る。
**人だけ**: 色 (赤と青)、縦横のずれ、線の折れ、拡大、端の切れ方、鍵、裂けと順、カーソル、OFF の後の残り。
- アプリから front を読む口は無い。層の道の絵はフレームバッファにも無い。front を読む KAPI は足さない。
- CPU の道 (NP21/W) は絵が front にあるので、エミュレータの画面の取得で場面ごとに見られる。層と写しの道は実機の写真。

## 6. 形式ごとの能力 (`overlay_hw` の欄)
`hw` は装置の検出と形式で決まる値なので、表の欄を形式と拡大に分ける。1 つの欄で YUY2・NEAREST だけを答えると、Rage 128 の I420 が `hw` = 0・`now_hw` = 1 になり、GeForce の NV12 (描いて写す) と同じ答えで、アプリは層と写しを見分けられない。
```c
/* sys/include/display_provider.h の struct gfx_provider */
u8 overlay_fmt;    /* bit f: 装置の層が形式 f (GFX2_VIDEO_FMT_*) を出せる。0 = 層が無い */
u8 overlay_filter; /* bit k: その層が拡大 k (GFX2_VIDEO_FILTER_*) を受ける */
```
- `gfx2_overlay_caps` の `hw`: SET の基本と OFF は `overlay_fmt != 0`。形式ごとは `(overlay_fmt >> fmt & 1) && (overlay_filter >> filter & 1)`。止める口だけ無い層は無いので、停止の bit は持たない。
- Trident の行: `overlay_fmt` = YUY2 の bit、`overlay_filter` = NEAREST の bit (答えは今と同じ)。
- Rage 128 の行: `overlay_fmt` = YUY2・UYVY・I420・YV12 の 4 bit、`overlay_filter` = NEAREST・BILINEAR・BICUBIC の 3 bit (`r128_overlay_check` が見る物と同じ)。GeForce ほかは 0 のまま。`hw` は画面を取る前でも変わらない装置の能力、`now_hw` は今の画面での候補 (Trident は `hw` = 1 でも動画の層を今は使わず、`now_hw` = 0)。
- 公開の `GFX2_Caps` の `overlay_hw`・`overlay_fmt` (今は 0) には触らない。部品へ渡す欄ではないので、ABI の世代も KAPI も変わらない。

## 7. 足す・変える物
置き場は新しい userland/system/gfxdiag_overlay.h (`gfxdiag_mpeg.h` と同じ形、全部 static。`gfxdiag.c` は 446 行なので足さない)。最初に全部をスタブ (`STUB(OV1)`、NOSYS を返す) で置く。
| 関数 | 引数 | 戻り値・失敗 |
|---|---|---|
| `overlay_pixel` | `int x, int y, int k, u8 yuv[3]` | 無し。§4 のこまの 1 画素。スタブは 0 を入れる |
| `overlay_fill` | `const GFX2_VideoFrame *f, int k` | 0。lock の番号はそのまま返す。平面ごとに lock → 行を pitch で書く → unlock |
| `overlay_set` | `struct overlay_diag *d, int frame, GXRect target, u32 filter, u32 key_mode, u32 check` | `gfx2_draw_extended` の戻り値 (`check` = 1 は HOW)。`src` はこまの全部、`head` は 0 |
| `overlay_bands` | `struct overlay_diag *d, GXRect r` | 0 か描画の番号。`r` の中の縞を塗って present |
| `overlay_caption` | `struct overlay_diag *d, const char *text` | 0 か描画の番号。見出しの行を黒で消して書き、present |
| `overlay_route_line` | `struct overlay_diag *d, int frame, const char *driver, GXRect target` | 0。`check` = 1 の答えが 0 なら 1 (`check`)、ほかは番号。`d->lines[]` に 1 行を書く |
| `overlay_motion` | `struct overlay_diag *d, GXRect target` | 0 か番号 (`fill`・`motion`・`cursor`)。場面 8 |
| `overlay_run` | `GX *g, u32 a, u32 ag, int w, int h, const char *driver, u32 colors, struct overlay_diag *d` | 0 か番号。場面 1〜9 と片付け。失敗しても片付けは全部通す |
`struct overlay_diag` は同じヘッダに置く: `g`・`screen`・`cursor`・`a`・`ag`・画面の幅と高さ・`GFX2_VideoAllocation frame[5]`・作れた枚数・M の 2 枚の番号・`key`・`char lines[4][72]`。実体は `gfxdiag.c` の static 1 つ。失敗の段は今の static `stage` に入れる (ヘッダは `stage` の定義の後で include する)。
**既存の変更**
- userland/system/gfxdiag.c: `video` の色の表を入れる 7 行を static `video_palette(GX *g)` に出し、`overlay_run` も呼ぶ。`run` に `overlay` の枝 (`gfx2_head_info` の後)。`main` は項目の一覧と Usage に `overlay`、route の行を出す、FAIL の行を `video` と同じ形 (`<段>` つき) で出す。約 +20 −8 行。
- build/apps.mk: `APP_DEP_gfxdiag` に新しいヘッダ (1 行)。両機種とも同じ一覧から組む。
- V/overlay.c `gfx2_overlay_caps`、sys/include/display_provider.h、sys/platform/pc98/gfx_selector.c (Trident の行)、sys/platform/powermac/display_provider.c (Rage 128 の行): §6。約 8 行。
- 文書: GFX3D_DESIGN §8 項 6 (`gfxdiag overlay` と形式ごとの番号)、GFX_LIB2_D5_DESIGN の `overlay_hw` の文、GFX_LIB2_D7_DESIGN の欄の名、GFX_LIB2_D4_DESIGN の `gfxdiag` の項目の一覧。
**触る既存の検査** (新しい検査も変異も足さない)
- 変異 2 本の目印: `gfx2_overlay_texture` は old を `a->provider->overlay_fmt : 0`、new を `a->provider->overlay_fmt | 1 : 0` に (V/overlay.c にこの綴りを 1 回だけ置く)。`gfx2_r1_scan` は old を `u8 overlay_fmt;`、new の末尾も同じ綴りに。
- `gfx2_gfxdiag_image` の sources に新しいヘッダを足す。
- `gfx2_overlay` (tests/support/fixtures/gfx2/gfx2_overlay.c): `provider.overlay_hw = 3` を `overlay_fmt`・`overlay_filter` の Trident と同じ値に替える。期待 (`f == 1 && k == 1` だけ `hw` = 1、基本と OFF は 1) は変わらない。
- `diag_wait` (lint) は `system/gfxdiag*` を見るので、新しいヘッダも自動で入る。待ちは `diag_wait_key` だけにする。
- `gfx2_abi` は変わらない。
**行数の見込み**: 合計 約 240 行 (うちヘッダ 約 190)。

## 8. 確かめていない事 [未]
- Rage 128 の VRAM のこまへの `gfx2_lock` は、後端に `kva` があり `gfx2_map` で写るので通る見込み。実機では見ていない。通らなければ `fill` で FAIL と出る。
- Rage 128 の `key_mode` = 0 (OV0 の鍵の制御 = 0) で動画が必ず上に出るか、端の `clipped_offset` の値が合うか。場面 1・5・7 が見る物そのもの。
- 16 色の平面の画面で、こまの 7 色が表の色にちょうど落ちるか (表に同じ色を入れてあるので落ちる見込み)。
- 時間切れの時に `diag_wait_key` が出す `Input timeout.` が、PC-98 の画面に重なるか。
