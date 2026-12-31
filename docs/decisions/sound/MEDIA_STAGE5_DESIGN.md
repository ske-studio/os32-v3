# mplay の段 5・6 の細部 (.m1v の動画 → .mpg = MPEG-1 + MP2)

> 状態: **現行 (2026-12-31)** — [MEDIA_DESIGN](MEDIA_DESIGN.md) (以下 MD) の段 5・6 の細部。違う所はこちらが正。段の状態は票 TASK_MEDIA が持つ。
> 印: 【確】= 実物を読むか PC で動かして確かめた、【未】= §9。略号: ML = userland/lib/media、GV = userland/lib/gfx/v2、V2 = sys/hal/gfx/v2、DV = sys/dev/video、PLM = lib/media/pl_mpeg/pl_mpeg.h (c871f2b。行番号はその版)。照合は ffmpeg 8.0.1 の実行ファイルだけ。
> 前提: 前景 1 本・協調切替、攻撃者なし、装置の故障の手当てなし、前の版との互換なし (U152)、x86 は MMX と FPU が要る、両機種で見え方は同じ、KAPI は変えない、スレッドは使わない、大きい単位でまとめて処理 (U194)。

## 0. MD から変えた決め
| # | MD | 変えた先 | 理由 |
|---|---|---|---|
| 1 | CPU の出口は `gfx2_video_blit` → present (§4) | **自作の行変換 → 画面へ `kapi->gfx2_submit` の HOSTDATA 1 件 → `gfx2_draw_present`**。カーネルのソフトの blit・ソフトの重ね合わせは使わない | V2/video_blit.c `video_blit` は 1 画素ごとに `video_sample_row` → `axis_init`・`tap`・1 バイトの `kmemcpy` × 3【確】 |
| 2 | `gfx2_draw_put` | 使わない (上の 1 件に)。`gfx2_draw_put` は 8 KiB の控えへ写して小分けに出す (GV/transfer.c `transfer`、GV/gx_internal.h `gx_queue`)。カーネルは 1 件で全面を受ける (V2/submit.c `run_draw`)【確】 | U194 |
| 3 | 画面は入った時のまま | **mplay が動画の間だけ、今と同じ大きさの 16 → 32 bit のモードへ替える** (§3-2、PM 決定) | GeForce の装置の道は RGB565 か XRGB8888 の画面でしか通らない (DV/geforce/gf3d_quad.c `gf3d_quad_check`)【確】。CPU の道も 16 bit が 32 bit の半分の量 |
| 4 | `vout_get`・`vout_fill`・`MVout.fr[4]`・`MFrame.hold`・`Media.fed` | **段 5・6 では作らない**。`MFrame` は pl_mpeg の面を指すだけ (写し 0)。pl_mpeg は渡した絵を自分の控えへ写すので、`put` の直後に `mq_eat` する | 面は次の `plm_video_decode` まで有効で、枠は出してから次を解く【確】(PLM:2855-2919)。段 7 (参照を持つ md_mpv) で足す |
| 5 | 主記憶の面 → `gfx2_video_upload` | **VRAM の面を `kapi->gfx2_lock` して行ごとに直に書く** (I420 も NV12 も同じ書き方。手本 userland/system/gfxdiag_overlay.h `overlay_fill`) | upload は NV12 に組んだ控えが要る (写し +1) |
| 6 | 面が STALE なら取り直す (§4) | 作らない。STALE は誤りで終わる | 全画面の前景 1 本で装置の世代が変わるのは装置の停止だけ |
| 7 | pl_mpeg は「そのまま + 包み」 | そのまま。**終わりの 2 つを包みで補う** (§2-3) | 無いと最後の絵の下が崩れ、最後の 1 枚が出ない【確】 |
| 8 | `mq_eat` は切り詰めた印の pts を消す (ML/mq.c `mq_eat`) | **残す**。絵の `media_unit` が、使った印の pts を消す (§4-2) | PES の時刻は「その中で最初に始まる絵」の物で、前の絵の尻を食べた時に消えてしまう【確】 |
| 9 | 16 色の画面 (PC-98 の標準 4 面) | 絵を断る (§6 の文)。音があれば音だけ流す | MMX の載る機体は PEGC を持つ。`GFX=pc98` を選んだ時だけ |
| 10 | GX は FILE ごと (MD §8 に決めなし) | **一度開いたら mplay の終わりまで閉じない** (PM 決定)。動画の後の音だけの曲の間は画面は黒いまま | モードの行き来を 1 往復にする。CUI・GUI とも同じ |
| 11 | `media_step` の頭でいつも `sndl_pump` (§3-4) | `ai` ≥ 0 の時だけ。`mio_copy` の中の `sndl_pump` も同じ (§4-5) | 装置を開いていないと INVAL (userland/lib/snd/pump.c `pump`)【確】。絵だけの FILE・`-v` で当たる |
| 12 | 段 5 は 620 行、段 6 は 440 行 | 段 5 を 5a・5b に割る (自作 約 600 + 230、検査 150 + 40)。段 6 は自作 約 330 + 検査 110 (§8) | 1 段 = 1 日 |
- 変えない: 公開の口 (sdk/include/os32/os32_media.h)、KAPI、`media_step` の順 (MD §3-4)、遅れ・終わりの表 (MD §3-5)。動画の送りは段 10 のまま、読みの塊は 32 KiB のまま (PM 決定)。

## 1. データの流れ (U194。352×240・1.4 Mbps・29.97 枚/秒での量)
| 通す所 | 1 回の量 | 単位と回数 | 写し | 並び・置き場 |
|---|---|---|---|---|
| ファイル → 塊 | **32 KiB** (下) | `sys_read` 1 回、約 5.3 回/秒 | 0 | `Mio.buf` |
| 塊 → 置き場 (.m1v) | 32 KiB | `mio_copy` が置き場へ 1 回 (今の ML/mr_raw.c `fill`) | 1 | 絵 512 KiB・印 256 |
| 塊 → 置き場 (.mpg) | 塊の中で始まる PES を全部 (2 KiB の pack なら 16 個) | PES 1 個に、頭は `mio_at`、中身は `mio_copy` 1 回 + 印 1 件 | 1 | 絵 512 KiB、音 64 KiB |
| 置き場 → 絵 1 枚 | 絵 1 枚 (約 5 KB、鍵は 15〜40 KB) | 開始符号を 32 bit ずつ探す (`media_unit`)。位置は覚えず毎回頭から | 0 | — |
| 絵 → pl_mpeg | 絵 1 枚 | `plm_buffer_write` 1 回 (中で memcpy) → すぐ `mq_eat` | 1 | pl_mpeg の控え 64 KiB から (足りなければ中で 2 倍) |
| pl_mpeg → 面 | 絵 1 枚 | `plm_video_decode` 1 回。中は 1 bit ずつ読む (§2-2、直さない) | 0 | pl_mpeg の中の Y・Cr・Cb (幅は 16 の倍数) × 3 枚 |
| 面 → VRAM (装置の道) | 絵 1 枚 (126 KB) | 平面ごとに lock 1 回 → 行ごとに `memcpy` (NV12 の色は MMX で 8 + 8 → 16 バイト、PowerMac は 32 bit) → unlock | 1 | VRAM の面 × 2 を交互 |
| 面 → 画面 (CPU の道) | 絵 1 枚 | **元の幅の 1 行を画面の形式まで変換** (MMX 8 画素ずつ / 32 bit の表) → 横の対応表で出来た画素を 1・2・4 バイトずつ拾って出力の行へ → 同じ元の行に当たる行は `memcpy` → **`gfx2_submit` 1 件** → present 1 回 | 2 (行の控え → 出力の枚 → カーネルが画面へ) | 出力の枚 = 的の幅 × 高さ × 1・2・4 バイト |
| 重ね合わせ | 絵 1 枚 | `GFX2_EXT_OVERLAY_SET` 1 回 | 0 | — |
- **読みの塊は 32 KiB のまま**。数字: 1.4 Mbps = 172 KiB/秒 = 5.3 塊/秒。HDD は 1 塊 約 12 ms (2.6 MB/s) で 65 ms/秒 (6.5 %、1 枚あたり 2.2 ms)、USB は 4.2 ms で 22 ms/秒 (2.2 %)。128 KiB にすると HDD は 1 回 約 48 ms (2.7 MB/s) で合計は同じ 65 ms/秒、止まる長さだけが 4 倍になり音の余裕 (約 70 ms) の 7 割を 1 回で使う。USB は 8.7 ms × 1.33 回 = 12 ms/秒で、得は 1 % (1 枚あたり 0.3 ms)。DVD の速さ (約 1 MB/秒) は段 7 で決める。

## 2. pl_mpeg の実物 (c871f2b、1 ファイル 4,439 行、SHA-256 3a8cb30c83c2a1147719c30fe0c8b93da2987aa43140077c575b39aaa75fc2c9、頭に `SPDX-License-Identifier: MIT`・Dominic Szablewski)【確】
### 2-1 使う物と切る物
- **無改変**で lib/media/pl_mpeg/pl_mpeg.h に置く (README.OS32 に版・SHA-256・使う関数・§2-3)。実装は ML/md_plm.c の中だけに `#include <stddef.h>` → `#define PLM_NO_STDIO` → `#define PL_MPEG_IMPLEMENTATION` → include。`<stddef.h>` を先に入れないと `size_t` が無くて組めない【確】。
- 使う関数: `plm_buffer_create_with_capacity` (PLM:1495、65,536)、`plm_buffer_write` (1535)、`plm_buffer_signal_end` (1568)、`plm_video_create_with_buffer` (2779、destroy = 1)、`plm_video_decode` (2855)、`plm_video_rewind` (2843)、`plm_video_destroy` (2794)。包みは同じ翻訳単位なので `struct plm_video_t` (2700) の `has_reference_frame`・`frame_backward` を読める。
- 切る旗は `PLM_NO_STDIO` だけ。分離 (`plm_demux_*`)・音 (`plm_audio_*`)・上位の `plm_*` を外す旗は無い。使わない関数と表は `-ffunction-sections -fdata-sections` と `--gc-sections` で落ちる (build/config.mk `PROGRAM_FLAGS`・`PROGRAM_LDFLAGS`)【確】。落ちた後の大きさは【未】(見積もり 約 20 KB)。
- **浮動小数点**: 使う道では `double` の `framerate`・`pixel_aspect_ratio`・`time` だけ。1 枚に int → double 1 回と割り算 1 回 (PLM:2915-2917)。IDCT・動き補償・逆量子化は整数【確】。包みはこの 3 つを使わない (大きさ・枚数・縦横比は読み手が頭から整数で取る、§4-1)。libm は要らない。
- 大きさと並び: 面は 3 枚ぶんを 1 回で確保 (PLM:3008、352×240 で 380 KB)。`plm_frame_t` の `y`・`cr`・`cb` は別々の平面で、幅は 16 の倍数に切り上げ (`y.width` が行の刻み)。**Cr が先**なので I420 へは `cb`・`cr` の順に渡す。
- **確保の失敗は見ていない** (`PLM_MALLOC` の直後に `memset`、PLM:1496-1497・3008)。足りなければアプリが落ちる。手当てはしない。
### 2-2 遅い所 (PC で 352×240・1.15 Mbps・300 枚を解いて数えた【確】。Ra266 の時間は見積もり)
| 所 | 1 枚あたり | 見積もり (266 MHz) |
|---|---|---|
| `plm_buffer_read` (1675) が 1 bit ずつ、毎回 `plm_buffer_has` (1656) | 36,100 回 + 45,600 回 | 7 ms |
| 動き補償 `plm_video_process_macroblock` (3345)、1 画素ずつ | 999 回 | 5 ms |
| IDCT (3538) 291 個、残差の足しと飽和 405 ブロック (`plm_clamp` を 1 画素ずつ) | — | 4 ms |
| 開始符号を 1 バイトずつ (1718)、ほか | — | 1〜3 ms |
- 合計 **17〜25 ms/枚** (PC の実測は 0.25 ms/枚。倍率 70〜100 は推算)。**直さない**。受入で 352×240・29.97 枚/秒の飛ばした絵が 1 % を超えたら、MD §4 のとおり段 7 の後に MPEG-1 も `md_mpv` に載せる。
### 2-3 動きの事実と、包みで補う 2 つ (PC で 1 枚ずつ渡して確かめた【確】)
- `plm_video_decode` は、今の絵の次の絵の開始符号が控えに入るまで 0 を返す (PLM:2890)。絵を 1 枚ずつ渡すと、**3 枚目を渡した時に 1 枚目が出て、以後は 1 枚渡すと 1 枚出る** (表示順)。途中の列の頭・GOP の頭は読み飛ばす (量子化の表の替えは効かない)。
- ① 終わりで最後の絵の最後の行が崩れる: 残りが 23 bit を切ると `plm_buffer_peek_non_zero` (1759) が 0 を返して切り上げる。→ `put(0)` で `{0,0,1,0xB7,0,0,0,0}` の 8 バイトを書いてから `plm_buffer_signal_end`。bars.m1v で最後の B の下の帯の明るさが 190 → 208 (正) になった。
- ② 流れが B の絵で終わると、最後の参照の絵が出ない (PLM:2868 が「直前が I か P」を求める)。→ `get` で `plm_video_decode` が 0、終わりを渡した後、`has_reference_frame` が 1 なら 0 にして `&frame_backward` を返す。bars.m1v で 29 → 30 枚。
- `flush` = `plm_video_rewind` (控えを空にし、参照なしに戻す)。その後の B は前の参照が無いので、枠が渡さない (MD §3-5「鍵の絵から始める時」)。

## 3. 絵の出口 vout (ML/vout.c、新設 約 320 行)
### 3-1 型と関数 (ML/media_int.h の MD §3-2 の物を置き換える)
```c
typedef struct MFrame { const u8 *pl[3]; u32 pitch[3]; s64 pts; } MFrame;          /* Y・Cb・Cr。主記憶。次の get まで有効 */
typedef struct MVout { GX *g; u32 a, ag, sid, sgen, sw, sh, fmt, cpp, w, h;        /* 画面の番号・大きさ・形式 (GFX2_FMT_*)、絵の大きさ (偶数に切り捨て) */
                       GXRect target; GFX2_VideoAllocation up[2]; u8 up_i, hw;   /* hw = 1: 重ね合わせ。形式 (NV12 か I420) は up[].frame.fmt */
                       u8 *line; u16 *xmap; u8 *out; } MVout;                      /* CPU の道: 画面の形式の 1 行 (w × cpp)、横の対応表、出力の枚 */
int  vout_open(MVout *v, GX *g, const MStream *s);   /* 0 / NOSYS (16 色の画面) / NOSPC / 装置の誤り */
int  vout_show(MVout *v, const MFrame *f);           /* 絵 1 枚を出す */
void vout_close(MVout *v);                           /* OVERLAY_OFF → gfx2_video_free × 2 → free。GX は閉じない */
static __attribute__((noinline)) void vout_yuv_row(u8 *dst, const u8 *y, const u8 *cb, const u8 *cr, u32 w, u32 fmt, u32 sy);   /* MMX。元の 1 行 → 画面の形式 */
static __attribute__((noinline)) void vout_uv_row(u8 *dst, const u8 *cb, const u8 *cr, u32 n);                                  /* MMX。NV12 の色の行 */
```
- `vout_yuv_row`: 色は BT.601 の狭い範囲 (Y 16〜235)。係数は 64 倍の整数 (74・102・52・25・129)、16 bit の語で飽和し 8 画素ずつ。XRGB8888 はそのまま格納、RGB565 は同じ輪の中で MMX で 4・8 画素ずつ詰める、8 bit は 8 画素ぶんの RGB に 4×4 の並びの dither (位相は**元の x と sy**) を足し、1286 を掛けた上の 16 bit (0〜304 で 51 で割った商と同じ) を段にして番号にする。輪の中の読み書きは MMX の型で直に行う (`-ffreestanding` では短い `memcpy` も関数の呼び出しになる。4 バイト以下は `__builtin_memcpy`)。画素は両機種とも下位のバイトから書く (V2/format.c `gfx2_px_write`)【確】。PowerMac と端数は 32 bit の C (表 5 本 × 256)。
- MMX の 2 関数は検査 `ring3_instructions` の `MMX` の表に名前を足し、終わりに `emms`。
### 3-2 画面のモード (呼び手 = mplay の仕事。`media_video` は渡された画面のまま使う)
1. 最初の動画で `gfx2_draw_enter(0, &g)` → `gfx2_draw_screen_info` で幅・高さ・色数。
2. 色数が 0 でなければ (8 bit か 16 色)、bpp = 16 → 32 の順に `gfx2_draw_mode_pick(g, {幅, 高さ, bpp}, &m)` → 取れたら `gfx2_draw_mode(g, m.id)`。**どちらかが失敗したら次の bpp**、どれもだめなら今のモードのまま (16 色なら `vout_open` が断る)。大きさは替えない。16 色の画面は `gfx2_draw_mode_pick` がいつも NOSYS (GV/modekey.c)【確】。GUI の端末からは GUI のモードを引き継ぐので (V2/session.c `gfx2_session_start`)【確】、16・32 bit なら何もしない。
3. **GX は mplay の終わりまで閉じない** (§0-10)。次の動画は開いている GX をそのまま使う (モードは替え済み)。動画の後の音だけの曲の間は画面は黒く、行も出さない。mplay の終わりに `gfx2_draw_close(g)` を 1 回。文字の画面はそこで戻り、GUI は mplay が終わった時に親のモード・色・画面が戻る (sys/kern/exec/exec_finish.inc `exec_reclaim_owned`)【確】。mplay はモードも色の表も自分では戻さない。
### 3-3 `vout_open` (上から順)
1. `gfx2_draw_screen` → `gfx2_draw_ident(g, screen, &a, &ag, &sid, &sgen)` (**`sgen` に 0 は渡せない**、GV/surface.c `gfx2_draw_ident`【確】)、`kapi->gfx2_session_info(a, &si)`。`si.colors` = 16 → NOSYS。`fmt` = `si.transfer_fmt` (INDEX8・RGB565・XRGB8888)。色数は装置の名前でなくこの値で決める。
2. **的**: 見せる幅 dw = w × `par_n` ÷ `par_d`、高さ dh = h。dw × sh ≤ sw × dh なら高さ = sh・幅 = dw × sh ÷ dh、違えば幅 = sw・高さ = dh × sw ÷ dw。どちらも偶数に切り捨て、中央に置く。画面を黒で `gfx2_draw_fill` → `gfx2_draw_present(g, 0)` (1 回)。
3. **装置の道**: `vfmt` を NV12 → I420 の順に、`gfx2_video_create(a, ag, vfmt, w, h, GFX2_POOL_VRAM, &up[i])` × 2 → `OVERLAY_SET` を `check` = 1 で (src = 絵の全部、target = 的、filter = BILINEAR、鍵なし) → `GFX2_HOW_HW` なら `hw` = 1 で決まり。面が取れない・HW でない時は返して次の形式へ (能力の問い合わせ `gfx2_ext_caps` は使わない。答えは `check` = 1 だけで足りる)。
4. どれも通らなければ **CPU の道**: `line` (w × cpp)、`xmap` (的の幅 × 2 バイト、値は x × w ÷ 的の幅)、`out` (的の幅 × 高さ × cpp) を確保。8 bit なら色の表 216 色を `gfx2_draw_palette(g, 16, 216, rgb)` (番号 16〜231 = 16 + r×36 + g×6 + b、各 0・51・…・255。0〜15 は触らない)。
### 3-4 `vout_show`
- **装置の道**: 出していない方 `up[up_i ^ 1]` の平面を順に `kapi->gfx2_lock(sid, 0, &va, &pitch)` → 行ごとに書く (Y は w バイト、I420 は Cb・Cr を w/2 バイト、NV12 は `vout_uv_row`。行の刻みは **lock が返した pitch**) → `gfx2_unlock` → `gfx2_draw_extended(g, 0, 0, 0, &set.h)` (`check` = 0) → `up_i ^= 1`。出している面の lock は BUSY になるので必ず 2 枚を交互 (V2/lock.c `gfx2_lock`)【確】。
- **CPU の道**: 出力の行 ty ごとに元の行 sy = ty × h ÷ 的の高さ。sy が前の行と同じなら前の出力の行を `memcpy`。違えば `vout_yuv_row(line, …, fmt, sy)` → `xmap` で `line` の画素を cpp バイトずつ拾って出力の行へ (cpp ごとに輪 1 本)。全部の行の後、`GFX2_Op{.op = GFX2_OP_HOSTDATA, .dst = sid, 的の矩形, .data = out, .pitch = 的の幅 × cpp}` を `kapi->gfx2_submit(a, &op, 1, ag, &done, &fence)` → `gfx2_draw_present(g, &target)`。**`.rop` は 0 のまま** (HOSTDATA で 0 以外は INVAL、V2/plan_actual.c `fields`)【確】。fence は待たない (present が順を守る)。
- 垂直同期は mplay からは待たない。Rage 128 の層は、面を替える時に装置が帰線を待つ (DV/rage128/r128_overlay.c `r128_overlay_display`)【確】。60 Hz で平均 約 8 ms・最長 約 17 ms。装置の作りは変えず、§7 の見積もりに足す。
### 3-5 装置ごとの違い (道は `vout_open` の `check` = 1 の答えで決まり、装置の名前では分けない)
| 装置 | mplay が替えた後 | 道 | 注 |
|---|---|---|---|
| PC-98 GeForce (Ra266)・PowerMac GeForce | 16 bit | 装置 (NV12、描いて写す) | 8 bit の画面では通らない。面は VRAM、行の刻みは 64 の倍数【確】 |
| PC-98 hal_emu (NP21/W) | 16 bit | 装置 (NV12 の層) | 的は画面の内、元の幅と高さは偶数 (sys/platform/pc98/video/hal_emu_layer.c)【確】。§3-3 の切り捨てで満たす |
| PC-98 Trident | 16 bit | CPU | 層は YUY2・NEAREST だけ。試さない |
| PC-98 Cirrus・PEGC | 8 bit のまま (ほかのモード無し)【確】 | CPU (216 色 + dither) | present が裏から表へ写す |
| PC-98 標準 4 面 | — | 断る (§0-9) | 640×400・16 色 |
| PowerMac Rage 128 | 16 か 32 bit (VRAM が足りる時) | 装置 (I420 の層) | NV12 は無い。Y の刻み 352 → 352、色 176 → 192 で整列 (番地 16、刻み 32・16 の倍数) を満たす【確】(MD §15 の未確認の答え)。絵は OF の幅・高さ × 2 まで。帰線待ちあり |
| PowerMac of_fb | そのまま (8 bit だけ)【確】 | CPU (216 色) | 1024×768 だと 1 枚 786 KB で遅い (§7) |
- CUI で入った時の色数は、Cirrus・PEGC・of_fb・Rage 128 が 8 bit、標準 4 面が 16 色【確】。hal_emu・GeForce・Trident の色数は【未】(設計は色数を見て決めるので、どちらでも同じ道に着く)。

## 4. media の絵の道 (ML/media.c・unit.c・md_plm.c・mr_raw.c)
### 4-1 開く
- **`mr_raw` の .m1v**: `probe` は頭が `00 00 01 B3` なら 85 点 (拡張子は見ない。PS の `00 00 01 BA` は段 6 の `mr_ps` が 85)。`raw_open` の頭で、12 bit の幅・高さ、4 bit の画素の形 (表 14 個: `par_n` = 10000、`par_d` = {10000, 6735, 7031, 7615, 8055, 8437, 8935, 9157, 9815, 10255, 10695, 10950, 11575, 12015})、4 bit の枚数 (`fps1000` = {23976, 24000, 25000, 29970, 30000, 50000, 59940, 60000})、18 bit のビットレート (× 400 bps) を読む。`period` = 1,000,000,000 ÷ `fps1000` (µs)。`cut` = 1、`codec` = MC_MPEG1、`v_name` = `MPEG-1`、`container` = `MPEG`。列の頭の直後に `00 00 01 B5` があれば MPEG-2 → MC_MPEG2 (段 7 まで「この形式は再生できません: %s (MPEG-2)」)。長さ: ビットレートが 0x3FFFF (可変) なら 0 (`--:--`)、違えば バイト × 8,000 ÷ bps、`frames` = 長さ × `fps1000` ÷ 1,000,000。
- **`prepare`** (今は `st[0]` を音と決め打ち)【確】: `st[0..nst)` を順に見て、MC_MPEG1・MPEG2・H264 の最初を `vi`、ほかの最初を `ai` にする。流れごとに: 表からデコーダーを探す (絵は `video` = 1 の行) → `open` → `info` の a_・v_ の欄 → 置き場 (音 64 KiB、絵 512 KiB、印 256)。`MEDIA_NOAUDIO` は `ai`、`MEDIA_NOVIDEO` は `vi` を −1 にして `used` = 0 (読み手は `used` = 0 の流れを積まない)。両方 −1 なら NOSYS。音の初めの時刻: `samples` = `st[ai].start` × Hz ÷ 1,000,000、`next_pts` = `start` (段 6)。
- **`media_video(m, g)`**: `g` = 0・`vi` < 0・`state` ≠ 1 は INVAL。`vout_open` → `has_vo` = 1、`info.how` = 装置の道なら `GFX2_HOW_HW`、CPU なら `GFX2_HOW_SW`。**`media_play`** で `vi` ≥ 0 かつ `has_vo` = 0 なら、絵のデコーダーを閉じ `vi` = −1・`used` = 0。`clock` = 音があれば 1、無ければ 0 (§4-4)。
### 4-2 絵の単位 (`media_unit` の `cut` = 1。`MStream` に `s64 gop_base; u32 gop_n;` を足す)
- 範囲: 置き場の頭 `r` から、最初の絵の開始符号 (`00 00 01 00`) P を探し、P + 4 より後の最初の「`B3`・`B8`・`00`」の開始符号までが 1 枚。つまり 1 枚は列の頭か GOP の頭か絵の頭で始まり、絵の頭をちょうど 1 つ含む。見つからない時: eof でなければ 0 (もっと要る)、eof なら置き場の終わりまでを 1 枚 (絵の頭が無ければ 2)。
- 探し方は 32 bit ずつ (語に 0 のバイトがある時だけバイトで確かめる)。位置は覚えない (置き場は `mq_room` で詰め直されるため)。
- 種類: P + 5 の bit 5〜3 (1 = I、2 = P、3 = B)。`key` = I、`ref` = B でない。表示番号 tr = P + 4 の 10 bit。
- 時刻: 範囲の中 (P より前) に GOP の頭 `B8` があれば、先に `gop_base += gop_n × period`、`gop_n` = 0。P のバイトを含む印の pts が NOPTS でなければ pts = その値、その印の pts を NOPTS に書き、`gop_base` = pts − tr × `period`。無ければ pts = `gop_base` + tr × `period`。最後に `gop_n++`。【確】av.mpg: 2 つ目の絵の PES (PTS 114,000) の中で最初に始まる絵は 3 つ目の GOP の B (tr 0) = 22 枚目で、(114,000 − 47,018) ÷ 90 kHz = 0.7442 秒 = 22 ÷ 30 + 0.0109。数え上げの値と一致。
### 4-3 包み (ML/md_plm.c、約 80 行)
- `open`: 控えと `plm_video_create_with_buffer` (確保の失敗は §2-1)。`put(u)`: `plm_buffer_write(u->p, u->n)`、pts を小さい順の表 (4 件) に入れる。いつも 0 を返し、枠はすぐ `mq_eat(u.eat)` する。`put(0)`: §2-3 ①。`get`: `plm_video_decode` (0 なら §2-3 ②) → `MFrame` に `y.data`・`cb.data`・`cr.data` と刻み (`y.width`・`cb.width`) を入れ、表の最小の pts を取り出して付ける。`flush`: `plm_video_rewind`、表を空に。`close`: `plm_video_destroy`。`video` = 1。pl_mpeg の `time` は使わない。
### 4-4 `media_step` に足す所 (順は MD §3-4 のまま: A 音 → B 出す → C 絵 → F 読む → G)
- 頭: `ai` ≥ 0 の時だけ `sndl_pump`。時計: `clock` = 1 は `aout_clock`、2 は `now` = `base_pts` + (`sys_time_now` の µs − `base_time`)、0 は止めたまま。
- **音が無い時の始まり**: 最初の絵が `wait` になるまで `clock` = 0。`wait` にした時に `now` = `base_pts` = その pts、`base_time` = 今、`clock` = 2 (最初の絵はすぐ出る)。`media_seek(0)` の後も同じ。
- B: `wait` があり `now` ≥ `wait->pts` → `vout_show` が成功 → `catching_up` = 0、`shown++`、`wait` = 0。
- C (`vi` ≥ 0 かつ `wait` が無い時): ① `get` が 1 → `wait`。② `media_unit` が 1 → 遅れの決め → `put` → `mq_eat(u.eat)`。0 → F (want = `vi`)。2 → `v_end` の 0 → 1 (`put(0)`) → 2。
- **遅れ** (解く前。`late` = `now` − `u.pts`): (a) `skip_key` が立っている間は、`key` の絵が来るまで全部捨て、`key` を渡した後も次の `ref` の絵までの B を捨てる。(b) `late` > 1 秒で `catching_up` = 0 → `flush` で消えた控えの絵を `dropped` に足し、`skip_key` = `catching_up` = 1 (その絵が `key` ならそのまま渡す)。1 枚出すまで再び `flush` しない。(c) `ref` = 0 かつ `late` ≥ `period` → 捨てる。捨てる = `mq_eat(u.eat)`・`dropped++`。**出し待ちの絵は遅れていても出す**。音と読む位置には触らない。段 5a は (c) だけ。(a)(b) は段 6 で足し、**`skip_key` の初期値を 1 にする** (鍵の絵から始める)。
- G: 絵の終わり = `v_end` = 2 かつ `wait` が無く、最後に出した絵の pts + `period` ≤ `now`。音の終わり = `aout_clock` の 1。全部終われば 1。音が先に終わったら `clock` = 2 に移し `base_pts` = `next_pts`・`base_time` = 今。絵が先に終わったら最後の絵のまま音が続く。`wait_ms` = 次の絵まで (最長 10)。
- **送り** (段 5・6 の範囲): `media_seek` を流れ 2 本に広げる (全部の置き場を空に、両方の `flush`、`pending` = `catching_up` = 0、`wait` = 0、`a_end`・`v_end` = 0、`gop_base` = got・`gop_n` = 0)。`mr_raw` の .m1v と `mr_ps` の `seek` は **us = 0 だけ受けて頭へ戻し、ほかは NOSYS** (mplay はそのまま再生を続ける。← で 10 秒より前に戻る時だけ頭から)。位置への送りは段 10。
### 4-5 音が無い時 (`ai` = −1) の枝 (`ao` に触らない)
| 関数 | `ai` ≥ 0 (今のまま) | `ai` = −1 |
|---|---|---|
| `media_step` の頭・A | `sndl_pump`、音を解く | どちらも通らない |
| `media_step` の G | `aout_clock` の 1 が音の終わり | 音は初めから終わり扱い。絵の終わりだけで 1 |
| `media_pause` | `aout_pause` | on: `clock` = 0。off: `base_pts` = `now`・`base_time` = 今、`clock` = 2 (最初の絵の前なら 0 のまま) |
| `media_pos` | `aout_clock` | `now` をそのまま返す |
| `media_seek` | `aout_reset(got)`、`samples` | `now` = got、`clock` = 0 (§4-4 の始まりへ) |
| `media_volume` | `sndl_voice_set` | INVAL のまま。mplay の `volume_media` は音が無ければ呼ばずに 0 |
| `media_close` | `aout_close` | `has_ao` = 0 なので通らない (今のまま) |
| `mio_copy` の間の `sndl_pump` | 呼ぶ | 呼ばない (`Mio` に `u8 pump` を足し、`prepare` が `ai` ≥ 0 の時に 1) |

## 5. PS の読み手 (ML/mr_ps.c、新設 約 230 行、段 6) と、音と絵の合わせ
- **形** (av.mpg を 1 バイトずつ見た【確】): pack は 2,048 バイトごと。MPEG-1 の pack の頭は 12 バイト (`00 00 01 BA`、次が `0010 xxxx`)。system header `BB`・詰め物 `BE` は長さで飛ばす。絵は `E0`、音は `C0`。PES の頭: 6 バイト (符号 + 長さ) → `FF` の詰め → `01` で始まる 2 バイト (STD) → `0010` なら PTS 5 バイト、`0011` なら PTS + DTS 10 バイト、`0F` なら無し。MPEG-2 の形 (pack 14 + 詰め、PES は `10` で始まり 3 バイト + 頭の長さ) も同じ関数で読む (約 10 行。絵が MPEG-2 なら段 7 まで音だけ流れる)。`BD` (AC-3・LPCM) は段 8。
- **`probe`**: 頭が `00 00 01 BA` = 85 点。
- **`open`**: 頭から 1 MiB か終わりまで PES の頭をたどる。まだ決まっていない絵 (`E0`〜`EF`) と音 (`C0`〜`DF`) だけ中身を見る。絵は `media_unit` と共用の `start_code` で列の頭 (`00 00 01 B3`) を探し、§4-1 の `mpv_header` で読む。音は `mp3dec_decode_frame` (pcm = 0) で最初の枠を探し Hz・ch・Layer (`a_name` = `MP1`〜`MP3`) を読む。見つからなければ次の PES へ。各 1 本が決まったら止める。`st[].pos` に列の頭と音の枠の位置を控え、PTS のある PES だけで決め、その PTS を流れの最初の時刻にする。`base` = その小さい方。`st[].start` = (その流れの最初の PTS − `base`) × 100 ÷ 9 µs。`container` = `MPEG-PS`。片方しか無ければ `nst` = 1。どちらも無ければ IO。
- **長さ**: 終わりの 64 KiB を読み、選んだ流れの最後の PTS − `base` (ms)。PTS が見つからなければ 0。`bitrate` = バイト × 8,000 ÷ 長さ。短い素材では最後の PES 1 個ぶん短く出る (av.mpg は 783 ms、中身は約 1.0 秒)。
- **`fill(m, want)`** (1 回 = 塊 1 つぶん): `pos` の PES の**頭だけ**を `mio_at(pos, 頭の長さ)` で見る → 選んだ流れなら `mq_room(中身)` → `mio_copy(pos + 頭, 書き先, 中身)` → `mq_put(n, pts か NOPTS, 0)` → `pos` を進める。これを、`pos` が最初に見た塊の終わりを越えるまで続ける。中身は塊をまたいでよい (`mio_copy` が残りを直に読む。64 KiB 弱の PES でも止まらない)。`used` = 0・eof の流れ・ほかの符号は `pos` を進めるだけ。`mq_room` が 0 → `m->full` = その流れ、その PES の手前で止まる (この回に 1 つも積んでいなければ 0、積んでいれば 1)。列の頭・音の枠より手前は積まない。末尾の長さ調べも同じく、符号の無い所は今の塊から `start_code` で次の `00 00 01` を探す。塊をまたぐ符号のため末尾 3 バイトを残す。ファイルの端で PES の頭が切れたら終わり (途中で頭が崩れた PES は 1 個飛ばす)、中身が切れたらある分だけ積む。`pos` が終わりなら 2。
- **時刻**: 絵の印には (PTS − `base`) × 100 ÷ 9。音は**最初の時刻 + 出した標本の数**で進め (今の `m->samples` のまま)、音の印の時刻は使わない。PTS の一周と跳びを詰めるのは段 8 (VOB のつなぎ目)。段 6 では手当てしない。
- **合わせ**: 時計は音 (MD §3-5)。絵は `now` ≥ pts で出す。音の先行ぶん (約 85〜93 ms) は `aout_clock` で引かれている。av.mpg は音が 0 ms、絵が 10.9 ms から。音と絵の始まりが大きくずれた素材の手当ては作らない (絵が先なら音が鳴るまで時計は 0 のまま)。
- **片方が来ない・片方が先に終わる**: MD §3-4 F・§3-5 のまま (`MEDIA_QMAX`)。音の装置が無い時は mplay が `MEDIA_NOAUDIO` で開き直す (§6)。

## 6. mplay (userland/cmds/mplay/)
```
mplay [-i] [-a|-v] [-r] [-t 分:秒] [-n 曲[-曲]] FILE...
  -a 音だけ (MEDIA_NOVIDEO、画面は替えない)   -v 絵だけ (MEDIA_NOAUDIO、音の装置は開かない)
  使い方の誤り (2): -a と -v の両方、-i と -a・-v、-v と CD の像。-a は CD の像・音だけの FILE では何もしない
```
- **開く順** (src_media.c `src_media_open`): `read_info(path, flags)` → 絵があり (`v_codec` が解ける・`-a` でない) → GX が無ければ §3-2 で開く → `media_video`。画面か `media_video` が失敗 → 音があれば `no_screen` を出して音だけ、無ければ `no_screen` で 1。次に音: `-v` でなく音があれば `out_open`。失敗 → 絵があれば `media_close` → `MEDIA_NOAUDIO` で開き直して `media_video` から (MD §2)、無ければ今の `音の装置がありません`。
- **GX の持ち主は mplay.c** (`static GX *screen`。開く関数 `screen_open` を mplay.h に出す)。`main` の終わりで `gfx2_draw_close` → 飛ばした絵の文。GX が開いている間は `play` は行を出さず、失敗の文は終わった後の文字の画面には残らない (終了値で分かる)。
- **画面**: 動画は全画面に絵だけ (文字・時間は出さない)。鍵は今のまま: 空白・← →・↑ ↓・n・p・q・ESC。← → は §4-4 (段 10 まで、頭へ戻る時だけ効く)。↑ ↓ は音が無ければ何もしない (`volume_media` が 0)。
- **終わり**: `close_media` = `media_info` で `shown`・`dropped` を合計に足す → `media_close`。mplay の終わりに、合計の `dropped` > 0 なら `dropped` の文を 1 行。終了値 0。
- **`-i`** (画面も音も開かない): `名前  長さ 00:01  MPEG-1 64x48 30.00fps + MP2 44.1kHz 1ch 64kbps`。絵だけは `+` より前だけ、音だけは今のまま。長さ 0 は `--:--`。
- **文言** (assets/i18n の 2 本、`app:mplay`。ほかは今の物):
  | id | ja | en |
  |---|---|---|
  | usage | `使い方: mplay [-i] [-a\|-v] [-r] [-t 分:秒] [-n 曲[-曲]] FILE...` | `Usage: mplay [-i] [-a\|-v] [-r] [-t min:sec] [-n track[-track]] FILE...` |
  | no_screen | `この画面では動画を表示できません` | `Cannot show video on this screen` |
  | no_video | `絵の流れがありません: %s` (-v で音だけの FILE。終了値 1) | `No video stream: %s` |
  | no_sound | `音の流れがありません: %s` (-a で絵だけの FILE。終了値 1) | `No audio stream: %s` |
  | dropped | `絵を %1$u 枚飛ばしました (全 %2$u 枚)` | `Skipped %1$u of %2$u pictures` |
- build/apps.mk `APP_GRP_mplay` に `$(GFX2_OBJ)`。build/app.conf の `gfx` は付いている【確】。assets/filetypes の .m1v・.mpg は段 10 (MD §12)。docs/manpages/mplay.1 に -a・-v と形式だけ足す。

## 7. 速さと大きさ (全部見積もり【未】。352×240・29.97 枚/秒 = 1 枚 33.4 ms)
| 物 (1 枚あたり ms) | Ra266 + GeForce (16 bit、装置) | Ra266 の CPU の道 (16 bit 640×480 / 8 bit) | G4 400 + Rage 128 |
|---|---|---|---|
| 読み (USB / HDD) | 0.7 / 2.2 | 同じ | 同じ程度 |
| 絵を解く (§2-2) | 17〜25 | 同じ | 10〜15 |
| 出す | VRAM へ 126 KB 2〜3 + SET 1〜5 | 変換 3〜4 + 枚を作る 4〜7 + 画面へ 614 KB 6〜10 / 8 bit は 6〜10 + 307 KB 3〜5 | VRAM へ 2〜3 + SET 1 + **帰線待ち 平均 8 (最長 17)** |
| 音 MP2 (段 6) | 2〜3 | 同じ | 1〜2 |
| 合計 | **23〜36 (境目)** | **33〜49 (届かない見込み、B が抜ける)** | **23〜30 (境目)** |
- 1 回の `media_step` は長くて絵 1 枚の復号 25 ms か表示 約 20 ms で、音の余裕 70 ms の内。届かない時は音は切れず B の絵が抜ける。32 bit の 640×480 は枚が 1.2 MB で、16 bit の約 2 倍かかる (16 bit を先に選ぶ理由)。
- 大きさ (x86): mplay.bin + 約 75 KB (pl_mpeg 20、vout 4、自作 5、libos32gfx2 の使う分 約 45)。RAM: 置き場 512 KiB + pl_mpeg 380 KB + 控え 64 KiB + CPU の道の枚 (16 bit 640×480 で 614 KB) = 約 1.0〜1.6 MB、VRAM 252 KB (装置の道)。

## 8. 変える所・検査・受入・段
### 8-1 ファイルと行 (自作。新しい関数は §3-1・§4・§5・§6 に名前で書いた物)
| ファイル | 段 | 行 | 中身 |
|---|---|---|---|
| lib/media/pl_mpeg/pl_mpeg.h・README.OS32、LICENSES/pl_mpeg.txt | 5a | (4,439 そのまま) | 頭の SPDX の行と作者名、MIT の全文。build/sources/ownership.mk に 3 行、THIRD_PARTY.md、userland/deploy.yaml、build/libs.mk `INC_libos32media` に `-Ilib/media/pl_mpeg` |
| ML/md_plm.c (新設) | 5a | 80 | §4-3 |
| ML/vout.c (新設) | 5a 220・5b 100 | 320 | 5a: `vout_open` の 1・2・4、`vout_show` の CPU の道、`vout_yuv_row`、`vout_close`。5b: 装置の道、`vout_uv_row` |
| ML/unit.c | 5a | +70 | `cut` = 1 |
| ML/mr_raw.c | 5a | +50 | .m1v の `probe`・`raw_open`・`raw_seek` の枝、`mpv_header` (mr_ps と共用) |
| ML/media.c | 5a 130・6 90 | +220 | `prepare` の 2 流れ、`media_video`、`media_play`、`media_step` の頭・B・C・G、§4-5 の枝、`media_close` (絵のデコーダー → `vout_close` → 読み手の順、MD §3-3)。6: 遅れ (a)(b)、音の初めの時刻、音が先に終わる、F の `MEDIA_QMAX` |
| ML/media_int.h・formats.c・mq.c・mio.c | 5a・6 | +20 | §3-1 の型、`MStream` の 2 欄、`Mio.pump`、`&md_plm`・`&mr_ps`、`mq_eat` の 1 行 |
| ML/mr_ps.c (新設) | 6 | 230 | §5 |
| mplay: src_media.c・mplay.c・mplay.h | 5a 40・5b 100 | +140 | 5a: `screen_open` (モードは替えない)・`media_video`・行を出さない・終わりで閉じる・`volume_media`。5b: モード、-a・-v、-i の絵の欄、文言、失敗の枝 |
| assets/i18n/ja.po・en.po、docs/manpages/mplay.1 | 5b | +25 | §6 |
| tests/support/fixtures/media/player.c、tests/sound/media_core.py、tests/registry.toml、tests/infra/ring3_instructions.py | 5a 150・5b 40・6 110 | +300 | 下 |
- 触る検査: `media_core`、`third_party_licenses`、`src_owner`・`build_sources`、`c_dialect`、`ring3_instructions` (`vout_yuv_row`・`vout_uv_row`)、`include_layers`・`link_layers` (libos32media → libos32gfx2)、`package_machines`、`docs_links`。新しい登録検査は無い (U156)。
- `media_core` の代役 (player.c): `gfx2_draw_screen`・`gfx2_draw_screen_info`・`gfx2_draw_ident`・`gfx2_draw_fill`・`gfx2_draw_present`・`gfx2_draw_palette`・`gfx2_draw_extended` (`check` = 1 の答えを場面で選ぶ) と、`kapi` の `gfx2_session_info`・`gfx2_submit` (受けた枚を控える)・`gfx2_lock`・`gfx2_unlock`・`sys_time_now` (検査が進める時計)。`gfx2_video_create`・`gfx2_video_free` は主記憶の代役。**実物と同じ断り方をさせる**: `gfx2_submit` は `rop` ≠ 0 で、`gfx2_draw_ident` は `sgen` = 0 で、`sndl_pump` は装置を開いていない時に INVAL。registry の `sources` に lib/media/pl_mpeg・sdk/include/os32/os32_gfx2*.h を足す。
### 8-2 素材 (tests/support/fixtures/media/。作って大きさと枚数を測った【確】)
`V` = `-f rawvideo -pix_fmt yuv420p -s 64x48 -r 30`、`C` = `-c:v mpeg1video -b:v 120k -g 12 -bf 2 -aspect 4:3`、`A` = `-c:a mp2 -ac 1 -b:a 64k -f mpeg`、`S` = `-f lavfi -i "sine=frequency=1000:sample_rate=44100:duration=秒"`。raw は README に載せる Python で書く: 64×48 の yuv420p、上 32 行が赤 (81,90,240)・緑 (145,54,34)・青 (41,240,110) の縦縞、下 16 行が明るさ 40 + 6k の灰 (k = こまの番号)。
| ファイル | 作り方 | 中身 |
|---|---|---|
| bars.m1v (2,414 B) | `ffmpeg V -i raw30.yuv C -f mpeg1video` | 30 枚、30 枚/秒、画素の形 1 (正方)、GOP 3 つ (10・12・8 枚)、I 3・P 9・B 18、B で終わる、ビットレートは可変の印 |
| av.mpg (14,336 B) | `ffmpeg V -i raw30.yuv S(1) C A` | 絵 30 枚 + MP2 39 枠 (44,928 標本)。pack 7 個、絵の PES 2 個 (PTS 48,000・114,000)、音の最初の PTS 47,018 |
| ashort.mpg (10,240 B) | `ffmpeg V -i raw30.yuv S(0.5) C A` | 絵 30 枚、音 20 枠 (23,040 標本) |
| vshort.mpg (12,288 B) | `ffmpeg V -i raw15.yuv S(1) C A` | 絵 15 枚 (GOP 10・5 枚、B で終わる)、音 39 枠 |
### 8-3 場面 (値は作り方から。ハッシュは使わない。絵は代役が受けた枚か面から、下の帯の平均の明るさと、上の 3 本の縞の色を見る)
1. (5a) bars.m1v、8 bit の画面、CPU の道: `shown` = 30・`dropped` = 0。出た順に k = 0〜29 (明るさ 40 + 6k ± 4)、最後の枚の下の帯が 214 ± 4 (§2-3 の ① ②)。縞は赤・緑・青の順 (番号を 216 色の表で戻して、主な成分が合う)。出た時刻の間は 33.3 ms (± 代役の時計の刻み)。音の装置は開かない (`sndl_pump` が呼ばれれば INVAL で落ちる)。`-i` 相当: `MPEG-1`・64×48・30,000・長さ 0。
2. (5a) 遅れ: 時計を 1 枚ごとに 50 ms 進める → `dropped` > 0、出た絵の k は増える一方、I と P (k = 0・3・6・9・12・15・18・21・24・27・29) は全部出る。
3. (5a) 止める・再開 (音なしの時計): 止めている間は枚が増えず、再開後に 30 枚で終わる。頭へ送る (`media_seek(0)`) と k = 0 からもう一度出る。
4. (5b) bars.m1v、16 bit の画面で `check` = 1 が NV12 に HW: 代役の面の Y の帯が 40 + 6k、色の行は Cb・Cr が交互で、赤の縞が (90, 240) ± 6。面は 2 枚を交互に使う。同じ画面で HW を断らせると、枚の画素が下位のバイトからの RGB565。`MEDIA_NOVIDEO` は NOSYS。
5. (6) av.mpg: PCM 44,928 フレーム・1 kHz (音は 1 秒ぶんで残りは無音。上昇交差 1,000 ± 3)、絵 30 枚が k の順。各絵が出た時の音の時計が 10.9 + 33.3k ms 以上で、その差が 40 ms 以内 (22 枚目以降も見る)。`MPEG-PS`・`MP2`・長さ 700〜1,100 ms。
6. (6) ashort.mpg: 音 23,040 フレームの後も絵 30 枚が出て終わる (時計が音から `sys_time_now` へ移る)。vshort.mpg: 絵 15 枚の後も音 44,928 フレームが出て終わる。
7. (6) av.mpg を `MEDIA_NOAUDIO`: 絵 30 枚、声は作られない。`MEDIA_NOVIDEO`: 音だけ、`gfx2_submit` は 0 回。時計を 2 秒飛ばす → 次の I の絵 (k = 12 か 24) から出て、その間の絵は `dropped` に入る。
- **変異 2 本**: ① ML/md_plm.c の §2-3 ② の「`frame_backward` を返す」を外す → 場面 1 の `shown` = 30。② ML/unit.c の「印の pts があればそれを使う」を外す → 場面 5 の 22 枚目以降の時刻。
### 8-4 受入 (両機種で同じ手順。利用者の入口から。長い素材は置かない)
1. (5) `mplay -i a.m1v` の行。`mplay a.m1v` (352×240・29.97 枚/秒・1.15 Mbps・30 秒、`testsrc2` で作る) が全画面に出て、縦横比が 4:3、終わると元の文字の画面に戻り `echo $?` が 0。GUI の端末からも同じで、終わると GUI に戻る。
2. (5) 空白で止まり、再開で続く。q で戻る。`mplay a.m1v b.wav` で、動画の後の曲の間は画面が黒く、終わると戻る。`gfxdiag overlay` の `route` と合わせて、どの道で出たかを記録 (Ra266 = GeForce、G4 = Rage 128、NP21/W)。
3. (5) 1 枚の時間: 30 秒の素材の全体の時間 (外から測る) と `dropped` の文の枚数。MD §7 の表を実測に書き換える。CPU の道も 1 台で見る (Ra266 を `GFX=trident` か NP21/W の Cirrus)。
4. (6) 1 秒ごとに白く光って 1 kHz が鳴る 60 秒の .mpg で、最後まで光と音がずれない。音が 5 秒短い物・絵が 5 秒短い物が終わって 0。`-a` は画面を替えずに鳴り、`-v` は音なしで出る。↑ ↓ が効く。
### 8-5 段 (別々の依頼にする)
| 段 | 動く物 | 中身 (行) | 完了の確かめ | この段が読む節 |
|---|---|---|---|---|
| 5a | `mplay a.m1v` が両機種で CPU の道 (入った時の画面のまま) で出る | pl_mpeg、md_plm、絵の単位、.m1v、media.c の絵の道と §4-5、vout の CPU の道、mplay の最小のつなぎ、場面 1〜3、変異 ① (自作 約 600 + 検査 150) | 両機種の `make all`、`media_core`、触る検査 | §0・§1・§2・§3-1・§3-3 (1・2・4)・§3-4 (CPU)・§4・§8 |
| 5b | 16 bit の画面と装置の道、-a・-v・-i、文言 | モード、重ね合わせ (NV12・I420)、mplay の枝、po・man、場面 4 (自作 約 230 + 検査 40) | 同上 + 受入 1〜3 | §3-2〜§3-5・§6・§7・§8-3 (4)・§8-4 |
| 6 | `mplay a.mpg` | mr_ps、2 流れ、合わせ、遅れ (a)(b)、終わり、場面 5〜7、変異 ② (自作 約 330 + 検査 110) | 同上 + 受入 4 | §4-4・§4-5・§5・§8-3 (5〜7)、MD §3-4・§3-5 |
- 順は 5a → 5b → 6。6 は 5a の後なら 5b と並べられる (media.c が重なるので、同じ実装者なら続けて)。

## 9. 未確認
| # | 未確認 | 確かめる所 |
|---|---|---|
| 1 | Ra266・G4 での 1 枚の時間 (§2-2・§7 は PC の実測に倍率を掛けた物) | 受入 3 |
| 2 | CUI で入った時の hal_emu・GeForce・Trident の色数 (§3-5) | 5a の受入 (どちらでも同じ道に着く) |
| 3 | 画面への HOSTDATA 1 件 (640×480) の時間 | 5a の実機 |
| 4 | 8 bit の画面で番号 16〜231 を書き換えた後、文字の画面に戻った時の色 | 5a の実機 |
| 5 | `--gc-sections` 後の pl_mpeg の大きさ、mplay.bin の増え | 5a のビルド |
| 6 | Trident の 16 bit のモードが実機で取れるか | 受入 |
| 7 | 64・128 KiB の読みの USB の速さ (32 KiB と 16 MiB しか測っていない) | 段 7 の前 |
| 8 | 市販の VCD から取った .mpg (音と絵の始まりのずれ、PTS の跳び) | 受入 4 の後 |

## 10. 確定 (2026-12-31、Opus のレビュー、PM が採否)
- 採った (実コードで確かめてから): HOSTDATA に `rop` を書かない、`gfx2_draw_ident` に `sgen` を渡す、`sndl_pump` は音がある時だけ、音が無い時の枝の表 (§4-5)、元の幅で画面の形式まで変換してから拾う、音が無い時の時計の始まり、PES は頭だけ見て中身を `mio_copy`、GX は終わりまで閉じない、Rage 128 の帰線待ちを見積もりに足す、代役に実物と同じ断り方、素材を `-aspect 4:3` で作り直し、pl_mpeg の確保の失敗、モードの切替の失敗は次の bpp、段 6 で `skip_key` の初めを 1。
- 削った: CPU の道の fence 待ち、装置の道の頭の `gfx2_draw_flush`、`gfx2_ext_caps` の問い合わせ、`fed`。
- 足した (レビューの 3 から出た物): `mio_copy` の中の `sndl_pump` も音がある時だけ (`Mio.pump`)。PES の中身が 32 KiB を超えて残る時に当たる。
- PM の決定: 動画の間だけ 16 → 32 bit に替える。動画の送りは段 10 のまま。読みの塊は 32 KiB のまま。ユーザーに聞く事は無い。
