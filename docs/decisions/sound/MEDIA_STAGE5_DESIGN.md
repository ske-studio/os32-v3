# mplay の段 5・6 の細部 (.m1v の動画 → .mpg = MPEG-1 + MP2)

> 状態: **現行 (2026-12-31)** — [MEDIA_DESIGN](MEDIA_DESIGN.md) (以下 MD) の段 5・6 の細部。違う所はこちらが正。段の状態は票 TASK_MEDIA が持つ。MPEG-1 の絵を解く所 (md_plm・pl_mpeg の復号) は段 9e で md_mpv に載せ替えた。この文書のその部分は段 5 の時点の記録で、今の形は [段 9e の細部](MEDIA_STAGE9E_DESIGN.md) が正。
> 印: 【確】= 実物を読むか PC で動かして確かめた、【未】= §9。略号: ML = userland/lib/media、GV = userland/lib/gfx/v2、V2 = sys/hal/gfx/v2、DV = sys/dev/video、PLM = lib/media/pl_mpeg/pl_mpeg.h (c871f2b。行番号はその版)。照合は ffmpeg 8.0.1 の実行ファイルだけ。
> 前提: 前景 1 本・協調切替、攻撃者なし、装置の故障の手当てなし、前の版との互換なし (U152)、x86 は MMX と FPU が要る、両機種で見え方は同じ、KAPI は変えない、スレッドは使わない、大きい単位でまとめて処理 (U194)。

## 0. MD から変えた決め
| # | MD | 変えた先 | 理由 |
|---|---|---|---|
| 1 | CPU の出口は `gfx2_video_blit` → present (§4) | **自作の行変換 → 画面へ `kapi->gfx2_submit` の HOSTDATA 1 件 → `gfx2_draw_present`**。カーネルのソフトの blit・ソフトの重ね合わせは使わない | V2/video_blit.c `video_blit` は 1 画素ごとに `video_sample_row` → `axis_init`・`tap`・1 バイトの `kmemcpy` × 3【確】 |
| 2 | `gfx2_draw_put` | 使わない (上の 1 件に)。`gfx2_draw_put` は 8 KiB の控えへ写して小分けに出す (GV/transfer.c `transfer`、GV/gx_internal.h `gx_queue`)。カーネルは 1 件で全面を受ける (V2/submit.c `run_draw`)【確】 | U194 |
| 3 | 画面は入った時のまま | **mplay が動画の間だけ 16・32 bit のモードへ替える。大きさは、装置の回路で出せて今の画面では縮めになる時だけ替える** (§3-2、U217) | GeForce の装置の道は RGB565 か XRGB8888 の画面でしか通らない (DV/geforce/gf3d_quad.c `gf3d_quad_check`)【確】。CPU の道も 16 bit が 32 bit の半分の量 |
| 4 | `vout_get`・`vout_fill`・`MVout.fr[4]`・`MFrame.hold`・`Media.fed` | **作らない**。`MFrame` は pl_mpeg の面を指すだけ (写し 0)。pl_mpeg は渡した絵を自分の控えへ写すので、`put` の直後に `mq_eat` する | 面は次の `plm_video_decode` まで有効で、枠は出してから次を解く【確】(PLM:2855-2919)。段 7 も面を番号で持つので要らない ([段 7 の細部](MEDIA_STAGE7_DESIGN.md) §3-3) |
| 5 | 主記憶の面 → `gfx2_video_upload` | **VRAM の面を `kapi->gfx2_lock` して行ごとに直に書く** (I420 も NV12 も同じ書き方。手本 userland/system/gfxdiag_overlay.h `overlay_fill`) | upload は NV12 に組んだ控えが要る (写し +1) |
| 6 | 面が STALE なら取り直す (§4) | 作らない。STALE は誤りで終わる | 全画面の前景 1 本で装置の世代が変わるのは装置の停止だけ |
| 7 | pl_mpeg は「そのまま + 包み」 | そのまま。**終わりの 2 つを包みで補う** (§2-3) | 無いと最後の絵の下が崩れ、最後の 1 枚が出ない【確】 |
| 8 | `mq_eat` は切り詰めた印の pts を消す (ML/mq.c `mq_eat`) | **残す**。絵の `media_unit` が、使った印の pts を消す (§4-2) | PES の時刻は「その中で最初に始まる絵」の物で、前の絵の尻を食べた時に消えてしまう【確】 |
| 9 | 16 色の画面 (PC-98 の標準 4 面) | 絵を断る (§6 の文)。音があれば音だけ流す | MMX の載る機体は PEGC を持つ。`GFX=pc98` を選んだ時だけ |
| 10 | GX は FILE ごと (MD §8 に決めなし) | **一度開いたら mplay の終わりまで閉じない** (PM 決定)。動画の後の音だけの曲の間は画面は黒いまま | モードの行き来を 1 往復にする。CUI・GUI とも同じ |
| 11 | `media_step` の頭でいつも `sndl_pump` (§3-4) | `ai` ≥ 0 の時だけ。`mio_copy` の中の `sndl_pump` も同じ (§4-5) | 装置を開いていないと INVAL (userland/lib/snd/pump.c `pump`)【確】。絵だけの FILE・`-v` で当たる |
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
| 面 → VRAM (NV12・I420) | 絵 1 枚 (126 KB) | 平面ごとに lock 1 回 → 行ごとに `mpeg_row_fast` か `memcpy` (NV12 の色は MMX で 8 + 8 → 16 バイト、PowerMac は 32 bit) → unlock | 1 | VRAM の面 × 3 を順に |
| 面 → 主記憶 (YUY2) | 絵 1 枚 (169 KB) | lock 1 回 → 行ごとに Y と Cb・Cr を詰める → unlock | 1 | 主記憶の面 × 3 を順に |
| 面 → 画面 (CPU の道) | 絵 1 枚 | **元の幅の 1 行を画面の形式まで変換** (MMX 8 画素ずつ / 32 bit の表) → 横の対応表で出来た画素を 1・2・4 バイトずつ拾って出力の行へ → 同じ元の行に当たる行は `memcpy` → 帯ごとに `gfx2_submit` 1 件 → present 1 回 | 2 (行の控え → 出力の枚 → カーネルが画面へ) | 出力の枚 = 的の幅 × 帯の行数 × 1・2・4 バイト |
| 重ね合わせ | 絵 1 枚 | `GFX2_EXT_OVERLAY_SET` 1 回 | 0 | — |
- **読みの塊は 32 KiB のまま**。数字: 1.4 Mbps = 172 KiB/秒 = 5.3 塊/秒。HDD は 1 塊 約 12 ms (2.6 MB/s) で 65 ms/秒 (6.5 %、1 枚あたり 2.2 ms)、USB は 4.2 ms で 22 ms/秒 (2.2 %)。128 KiB にすると HDD は 1 回 約 48 ms (2.7 MB/s) で合計は同じ 65 ms/秒、止まる長さだけが 4 倍になり音の余裕 (約 70 ms) の 7 割を 1 回で使う。USB は 8.7 ms × 1.33 回 = 12 ms/秒で、得は 1 % (1 枚あたり 0.3 ms)。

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
- 合計 **17〜25 ms/枚** (PC の実測は 0.25 ms/枚。倍率 70〜100 は推算)。段 9e で `md_mpv` に載せ替えた ([段 9e の細部](MEDIA_STAGE9E_DESIGN.md))。上の表は載せ替える前の pl_mpeg の値。
### 2-3 動きの事実と、包みで補う 2 つ (PC で 1 枚ずつ渡して確かめた【確】)
- `plm_video_decode` は、今の絵の次の絵の開始符号が控えに入るまで 0 を返す (PLM:2890)。絵を 1 枚ずつ渡すと、**3 枚目を渡した時に 1 枚目が出て、以後は 1 枚渡すと 1 枚出る** (表示順)。途中の列の頭・GOP の頭は読み飛ばす (量子化の表の替えは効かない)。
- ① 終わりで最後の絵の最後の行が崩れる: 残りが 23 bit を切ると `plm_buffer_peek_non_zero` (1759) が 0 を返して切り上げる。→ `put(0)` で `{0,0,1,0xB7,0,0,0,0}` の 8 バイトを書いてから `plm_buffer_signal_end`。bars.m1v で最後の B の下の帯の明るさが 190 → 208 (正) になった。
- ② 流れが B の絵で終わると、最後の参照の絵が出ない (PLM:2868 が「直前が I か P」を求める)。→ `get` で `plm_video_decode` が 0、終わりを渡した後、`has_reference_frame` が 1 なら 0 にして `&frame_backward` を返す。bars.m1v で 29 → 30 枚。
- `flush` = `plm_video_rewind` (控えを空にし、参照なしに戻す)。その後の B は前の参照が無いので、枠が渡さない (MD §3-5「鍵の絵から始める時」)。

## 3. 絵の出口 vout (ML/vout.c)
### 3-1 型と持ち主 (宣言は ML/media_int.h)
- `MFrame` は絵を指すだけ: MPEG-1 は pl_mpeg の平面 (`pl`・`pitch`)、MPEG-2 は `MVout` の面 (`vf`)。次の `get` まで有効。
- `MVout` は復元用の面 3 枚 (MPEG-2 だけ。参照 2 枚と B 用 1 枚) と、それとは別に、重ね合わせ用の 3 枚か CPU の出力の枚を持つ。大きさは偶数に切り捨てた幅・高さ。GX は閉じない。
- `vout_yuv_row`: 色は BT.601 の狭い範囲 (Y 16〜235)。係数は 64 倍の整数 (74・102・52・25・129)、16 bit の語で飽和し 8 画素ずつ。XRGB8888 はそのまま格納、RGB565 は同じ輪の中で MMX で 4・8 画素ずつ詰める、8 bit は 8 画素ぶんの RGB に 4×4 の並びの dither (位相は**元の x と sy**) を足し、1286 を掛けた上の 16 bit (0〜304 で 51 で割った商と同じ) を段にして番号にする。輪の中は短い `memcpy` を使わない (`-ffreestanding` では関数の呼び出しになる)。画素は両機種とも下位のバイトから書く (V2/format.c `gfx2_px_write`)【確】。PowerMac と端数は 32 bit の C (表 5 本 × 256)。
- MMX の 2 関数 (`vout_yuv_row`・`vout_uv_row`) は検査 `ring3_instructions` の `MMX` の表に名前を足し、終わりに `emms`。
### 3-2 画面のモード (呼び手 = mplay の仕事。`media_video` は渡された画面のまま使う)
1. 動画ごとに、ファイルを開いた後・絵を出す前に画面を選び直す (`screen_open`)。最初の動画で `gfx2_draw_enter(0, &g)`。`gfx2_draw_screen_info` と `gfx2_session_info` で今の幅・高さ・深さを読む。
2. 深さは、今が 16・32 bit ならその深さから、8 bit・16 色なら 16 から、32 まで順に試す。大きさは、動画を装置の回路 (層か MPEG の復元) で出せて今の画面では縮めになる時だけ、装置の一覧から縮めずに入る面積が一番小さいモードを選ぶ (`smallest_fit`、U217)。回路が層だけで、元の幅が `GFX2_Caps.overlay_max_w` を超える時 (Trident は 384) は大きさを替えず CPU の道で描く。深さか大きさが今と違う時は `gfx2_draw_mode_pick` → `gfx2_draw_mode` で替え、**失敗したら次の深さ**、どれもだめなら今のモードのまま (16 色なら `vout_open` が断る)。MPEG の復元は装置でできるのに 16 bit では画面へ写せない時も 32 を試す。16 色の画面は `gfx2_draw_mode_pick` がいつも NOSYS (GV/modekey.c)【確】。GUI の端末からは GUI のモードを引き継ぐ (V2/session.c `gfx2_session_start`)【確】。
3. **GX は mplay の終わりまで閉じない** (§0-10)。次の動画は開いている GX をそのまま使い、1・2 でモードを選び直す。動画の後の音だけの曲の間は画面は黒く、行も出さない。mplay の終わりに `gfx2_draw_close(g)` を 1 回。文字の画面はそこで戻り、GUI は mplay が終わった時に親のモード・色・画面が戻る (sys/kern/exec/exec_finish.inc `exec_reclaim_owned`)【確】。mplay はモードも色の表も自分では戻さない。
### 3-3 `vout_open` の決まり
- 16 色の画面は NOSYS、的の幅か高さが 0 なら INVAL。色数は装置の名前でなく `gfx2_session_info` の値で決める。`gfx2_draw_ident` の `sgen` に 0 は渡せない【確】。
- **的**: 見せる幅は w × `par_n` ÷ `par_d`、高さは h。画面に収まる最大で縦横比を保ち、偶数に切り捨てて中央に置く。画面は先に黒で塗って 1 回出す。
- **重ね合わせの道**: VRAM の NV12・I420 (ともに BILINEAR)、主記憶の YUY2 (NEAREST) の順に面 3 枚を取り、`OVERLAY_SET` を `check` = 1 で問う (絵の全部 → 的、鍵なし)。`GFX2_HOW_HW` なら決まり。通らなければ返して次の形式へ (答えは `check` で足りるので `gfx2_ext_caps` は使わない)。
- 面の形式から置き場と SET のフィルターを決める。YUY2 は音が始まる前に面 0 を黒 (16・128・16・128) で埋めて SET を 1 回出す。
- どれも通らなければ **CPU の道**。8 bit の画面では番号 16〜231 に 216 色 (各 0・51・…・255) を置き、0〜15 は触らない。確保か色の設定に失敗したら `vout_close` で片付ける。
### 3-4 `vout_show` の決まり
- **重ね合わせの道**: 次の面へ、lock が返した刻みで行ごとに書き、`OVERLAY_SET` が成功した時だけ面の番号を替える。直前に外した面は次の SET が成功するまで書かないので、3 枚を順に使う【確】。
- YUY2 は各行で `vout_uv_row` を 2 回呼ぶ。まず後ろ半分に Cb・Cr を交互に並べ (幅 w/2)、次に行頭から Y とその色を交互に書く (幅 w、Y0・Cb・Y1・Cr の順)。色の 1 行を輝度の 2 行で使う。
- **CPU の道**: 元の幅の 1 行を画面の形式まで変換してから横に拾う。同じ元の行に当たる出力の行は写す。帯 (32,768 バイト ÷ 出力の 1 行のバイト数、最低 8 行) ごとに HOSTDATA → present。**`.rop` は 0 のまま** (0 以外は INVAL、V2/plan_actual.c `fields`)【確】。fence は待たない (present が順を守る)。
- **途中の音の補充**: 絵 1 枚を出す時間が音の余裕 (約 70 ms) を超える機械があるので、音がある時は途中で `sndl_pump` を呼ぶ。CPU の道は帯ごと。重ね合わせの道は先頭の平面 (輝度または YUY2) の unlock 後。
- 垂直同期は mplay からは待たない。Rage 128 の層は、面を替えた後は、次の切り替えの前に、帰線がまだなら装置が待つ (DV/rage128/r128_overlay.c `overlay_lock`、[速さの段](MEDIA_SPEED_DESIGN.md) §3)【確】。
### 3-5 装置ごとの違い (道は `vout_open` の `check` = 1 の答えで決まり、装置の名前では分けない)
| 装置 | mplay が替えた後 | 道 | 注 |
|---|---|---|---|
| PC-98 GeForce (Ra266)・PowerMac GeForce | 16 bit | 装置 (NV12、描いて写す) | 8 bit の画面では通らない。面は VRAM、行の刻みは 64 の倍数【確】 |
| PC-98 hal_emu (NP21/W) | 16 bit | 装置 (NV12 の層、VRAM 不足時は主記憶の YUY2 も試す) | 的は画面の内、元の幅と高さは偶数 (sys/platform/pc98/video/hal_emu_layer.c)【確】。§3-3 の切り捨てで満たす |
| PC-98 Trident | 16 か 32 bit、切替不可なら 8 bit | 装置 (YUY2・NEAREST) | [動画の層](../realhw/TRIDENT_OVERLAY_DESIGN.md)。元の幅が 384 を超える動画は今の解像度で CPU。384 以下も、縮める時と VRAM に 1 面も取れない時は CPU。Ra266 は 16 bit の 352×240 で回路を確認 (版 071b6aa)、CPU へ回す直しは実機未確認。追加の画面は 8 bit の 3 つを版 7c490cb8 で確認 |
| PC-98 Cirrus・PEGC | 8 bit のまま (ほかのモード無し)【確】 | CPU (216 色 + dither) | present が裏から表へ写す |
| PC-98 標準 4 面 | — | 断る (§0-9) | 640×400・16 色 |
| PowerMac Rage 128 | 16 か 32 bit (VRAM が足りる時) | 装置 (I420 の層) | NV12 は無い。Y の刻み 352 → 352、色 176 → 192 で整列 (番地 16、刻み 32・16 の倍数) を満たす【確】。絵は OF の幅・高さ × 2 まで。帰線待ちあり。int-1231l では画面が黒かった (重ね合わせの色の鍵の設定)。直した版で絵が出た (MD §7) |
| PowerMac of_fb | そのまま (8 bit だけ)【確】 | CPU (216 色) | 1024×768 だと 1 枚 786 KB で遅い |
- CUI で入った時の色数は、Cirrus・PEGC・of_fb・Rage 128 が 8 bit、標準 4 面が 16 色【確】。hal_emu・GeForce・Trident の色数は【未】(設計は色数を見て決めるので、どちらでも同じ道に着く)。

## 4. media の絵の道 (ML/media.c・unit.c・md_plm.c・mr_raw.c。順は MD §3-4)
### 4-1 開く
- **見分け**: 頭が `00 00 01 B3` なら `mr_raw` が 85 点 (拡張子は見ない)。
- **列の頭** (`mpv_header`、`mr_ps` と共用): 幅・高さ 12 bit、画素の形 4 bit、枚数/秒 4 bit、ビットレート 18 bit (× 400 bps)。1 本 64 バイトの量子化表が 0〜2 本続くので、列の拡張まで見るには 160 バイト要る。列の拡張 `00 00 01 B5` があれば MPEG-2 ([段 7 の細部](MEDIA_STAGE7_DESIGN.md) §6)。
- **長さ** (.m1v・.m2v): バイト × 8,000 ÷ bps。ビットレートが 0 か 0x3FFFF (可変) なら不明 (`--:--`)。
- **`prepare`**: 流れを順に見て、音と絵の最初の 1 本ずつを選ぶ。絵は形式名・大きさを先に `MediaInfo` へ写すので、`why` が立つ流れ・`MEDIA_NOVIDEO` で外す時も名前が引ける。`MEDIA_NOAUDIO`・`MEDIA_NOVIDEO` で外した流れは読み手が積まない。両方無くなれば NOSYS。
- **`media_video`** を呼ばずに `media_play` すると、絵のデコーダーを閉じて音だけになる。`info.how` は、MPEG-2 の復元か重ね合わせを装置がするなら HW、ほかは SW。
### 4-2 絵の単位 (`media_unit` の `cut` = 1)
- 1 枚 = 列の頭か GOP の頭か絵の頭から、次の「列・GOP・絵」の開始符号の手前まで。絵の頭をちょうど 1 つ含む。eof なら置き場の終わりまで。
- 時刻は段 7 §4 の表示順で積む。P を含む印の PTS は一度だけ使い、印を NOPTS に戻す。PTS があれば流れごとの補正量 `shift` (初めは 0、単位は µs) を足す。補正後の値が見積もった次の絵の時刻と前後どちらかへ 1 秒を超えて違えば、別の動画とのつなぎ目とみなし、その差を `shift` に加えて今回から合わせる。最初の絵は `disp` をその pts に合わせるだけで、つなぎ目とは見ない (段 7 の細部 §4)。
- 印に PTS が無い絵は見積もりを使う。【確】av.mpg の 2 つ目の絵の PES で最初に始まる B の時刻は (114,000 − 47,018) ÷ 90 kHz = 0.7442 秒。
### 4-3 包み (ML/md_plm.c)
- 渡した絵の pts を小さい順に 4 件まで持ち、出た絵に小さい物から付ける (pl_mpeg の `time` は使わない)。5 件目が残る事は無い作りで、当たれば IO。終わりの補いは §2-3。
### 4-4 `media_step` の決まり
- 一時停止中に絵がある時は、音の補充の後で 2 (10 ms) を返す。音だけなら、止めている間も送り先の読み込みと枚の用意を続ける。
- **音が無い時の始まり**: 最初の絵が `wait` になるまで `clock` = 0。`wait` にした時に `now` = `base_pts` = その pts、`base_time` = 今、`clock` = 2 (最初の絵はすぐ出る)。`media_seek(0)` の後も同じ。
- 絵の `put` が `OS32_ERR_NOSYS` を返し、音があれば、絵を外して音だけで続け、`info.v_why` を立てる。mplay が「この形式は再生できません」を出す (§6)。音が無ければその誤りを返す。
- **遅れ** (解く前。`late` = `now` − `u.pts`) の規則は段 7 の細部 §7 の (a)〜(e) が正。`skip_key` の初めは 1 (鍵の絵から始める)。捨てた絵も、`flush` で消えた控えの絵も `dropped` に数える。出し待ちの絵は遅れていても出す (1 秒を超えて次の鍵へ飛ぶ時だけ捨てる)。音と読む位置には触らない。
- 絵の終わり = 残りを出し尽くし、最後の絵を 1 周期見せた時。音が先に終わったら、最後の枚の終わりの時刻から `sys_time_now` の時計へ移る。絵が先に終わったら最後の絵のまま音が続く。
- **送り**: .m1v・.m2v と PS は 0 だけ受けて頭へ戻し、ほかは NOSYS (mplay はそのまま再生を続ける)。位置への送りは [段 10](MEDIA_STAGE10_DESIGN.md) で入った。
### 4-5 音が無い時 (`ai` = −1) の枝 (`ao` に触らない)
| 関数 | `ai` ≥ 0 (今のまま) | `ai` = −1 |
|---|---|---|
| `media_step` の頭・A | `sndl_pump`、音を解く | どちらも通らない |
| `media_step` の G | `aout_clock` の 1 が音の終わり | 音は初めから終わり扱い。絵の終わりだけで 1 |
| `media_pause` | `aout_pause` | on: `clock` = 0。off: 今の時刻から基準を取り直す (最初の絵の前なら 0 のまま) |
| `media_pos` | `aout_clock` | `now` をそのまま返す |
| `media_seek` | `aout_reset(got)`、`samples` | `now` = got、`clock` = 0 (§4-4 の始まりへ) |
| `media_volume` | `sndl_voice_set` | INVAL のまま。mplay の `volume_media` は音が無ければ呼ばずに 0 |
| `media_close` | `aout_close` | `has_ao` = 0 なので通らない (今のまま) |
| `mio_copy` の間の `sndl_pump` | 呼ぶ | 呼ばない (`Mio.pump` = 0) |

## 5. PS の読み手 (ML/mr_ps.c) と、音と絵の合わせ
- **形** (av.mpg を 1 バイトずつ見た【確】): pack は 2,048 バイトごと。MPEG-1 の pack の頭は 12 バイト (`00 00 01 BA`、次が `0010 xxxx`)。system header `BB`・詰め物 `BE` は長さで飛ばす。絵は `E0`、音は `C0`。PES の頭: 6 バイト (符号 + 長さ) → `FF` の詰め → `01` で始まる 2 バイト (STD) → `0010` なら PTS 5 バイト、`0011` なら PTS + DTS 10 バイト、`0F` なら無し。MPEG-2 の形 (pack 14 + 詰め、PES は `10` で始まり 3 バイト + 頭の長さ) も同じ関数で読む。`BD` (AC-3・LPCM) は段 8。
- **`probe`**: 頭が `00 00 01 BA` = 85 点。
- **`open`**: 頭から 1 MiB か終わりまで PES の頭をたどり、絵 (`E0`〜`EF`) と音 (`C0`〜`DF`) を 1 本ずつ決める。PTS のある PES だけを使い、中に列の頭・音の枠 (`mp3dec_decode_frame`) が見つからなければ次の PES へ。最初の PTS の小さい方を 0 とし、各流れの始まりはそこからの差 × 100 ÷ 9 µs。片方しか無くてもよい。どちらも無ければ IO。
- **長さ**: 終わりの 64 KiB を読み、選んだ流れの最後の PTS − `base` (ms)。PTS が見つからなければ 0。`bitrate` = バイト × 8,000 ÷ 長さ。短い素材では最後の PES 1 個ぶん短く出る (av.mpg は 783 ms、中身は約 1.0 秒)。
- **`fill`** は、最初に見た塊の終わりを越えるまで PES を続けて積む。頭だけを `mio_at` で見て、中身は `mio_copy` 1 回 (塊をまたいでよい)。入らない時はその PES の手前で止まる。列の頭・音の枠より手前は積まない。符号の無い所は次の `00 00 01` を探し、塊をまたぐ符号のため末尾 3 バイトを残す。端で頭が切れた PES は捨て、中身が切れたらある分だけ積む。
- **時刻**: 絵の印には (PTS − 最初) × 100 ÷ 9。音は**最初の時刻 + 出した標本の数**で進め、音の印の時刻は使わない。つなぎ目の跳びは絵の側で詰める (§4-2)。PTS の一周は段 8。
- **合わせ**: 時計は音 (MD §3-5)。絵は `now` ≥ pts で出す。音の先行ぶん (約 85〜93 ms) は `aout_clock` で引かれている。av.mpg は音が 0 ms、絵が 10.9 ms から。音と絵の始まりが大きくずれた素材の手当ては作らない (絵が先なら音が鳴るまで時計は 0 のまま)。
- **片方が来ない・片方が先に終わる**: MD §3-4 F・§3-5 のまま (`MEDIA_QMAX`)。音の装置が無い時は mplay が `MEDIA_NOAUDIO` で開き直す (§6)。

## 6. mplay (userland/cmds/mplay/)
書式と使い方の誤りは MD §8。`-a` は CD の像・音だけの FILE では何もしない。
- **開く順** (src_media.c `src_media_open`): `read_info(path, flags)` → 絵があり (`v_codec` が解ける・`-a` でない) → §3-2 で画面を開くか選び直す → `media_video`。画面か `media_video` が失敗 → 音があれば `no_screen` を出して音だけ、無ければ `no_screen` で 1。次に音: `-v` でなく音があれば `out_open`。失敗 → 絵があれば `media_close` → `MEDIA_NOAUDIO` で開き直して `media_video` から (MD §2)、無ければ今の `音の装置がありません`。
- **GX の持ち主は mplay.c**。GX が開いている間は行を出さない。PowerMac は画面を閉じる時に文字が消えるので、絵を出せなかった FILE の「この形式は再生できません」は控えておき、終わりに `gfx2_draw_close` → 控えた文 (同じ FILE は 1 回) → 飛ばした絵の文の順に出す。画面をまだ開いていなければその場で出す。ほかの失敗の文 (読み出せない・開けないなど) はその場で出すので、画面を閉じた後に残らない (終了値で分かる)。
- **画面**: 動画は全画面に絵だけ (文字・時間は出さない)。鍵は今のまま: 空白・← →・↑ ↓・n・p・q・ESC。← → の動きは [段 10](MEDIA_STAGE10_DESIGN.md) §3。↑ ↓ は音が無ければ何もしない (`volume_media` が 0)。
- **終わり**: 全部の FILE の `dropped` の合計が 0 でなければ、文を 1 行。終了値 0。
- 文言は assets/i18n の `app:mplay` (決めは MD §6)。.m1v・.mpg は assets/filetypes にある (段 10)。

## 7. 速さと大きさ (1 枚の内訳は見積もり。全体の実測と合否は MD §7。352×240・29.97 枚/秒 = 1 枚 33.4 ms)
| 物 (1 枚あたり ms) | Ra266 + GeForce (16 bit、装置) | Ra266 の CPU の道 (16 bit 640×480 / 8 bit) | G4 400 + Rage 128 |
|---|---|---|---|
| 読み (USB / HDD) | 0.7 / 2.2 | 同じ | 同じ程度 |
| 絵を解く (§2-2) | 17〜25 | 同じ | 10〜15 |
| 出す | VRAM へ 126 KB 2〜3 + SET 1〜5 | 変換 3〜4 + 枚を作る 4〜7 + 画面へ 614 KB 6〜10 / 8 bit は 6〜10 + 307 KB 3〜5 | VRAM へ 2〜3 + SET 1 + **帰線待ち 平均 8 (最長 17)** (速さの段 A の前) |
| 音 MP2 (段 6) | 2〜3 | 同じ | 1〜2 |
| 合計 | **23〜36 (境目)** | **33〜49 (届かない見込み、B が抜ける)** | **23〜30 (境目)** |
- 32 bit の 640×480 は枚が 1.2 MB で、16 bit の約 2 倍かかる (16 bit を先に選ぶ理由)。
- 大きさ (x86): mplay.bin + 約 75 KB (pl_mpeg 20、vout 4、自作 5、libos32gfx2 の使う分 約 45)。RAM: 置き場 512 KiB + pl_mpeg 380 KB + 控え 64 KiB + CPU の道の枚 (16 bit 640×480 で 614 KB) = 約 1.0〜1.6 MB、VRAM 約 380〜392 KB (装置の道の 3 枚)。

## 8. 検査・受入
### 8-1 代役
- `media_core` の代役 (player.c): `gfx2_draw_screen`・`gfx2_draw_screen_info`・`gfx2_draw_ident`・`gfx2_draw_fill`・`gfx2_draw_present`・`gfx2_draw_palette`・`gfx2_draw_extended` (`check` = 1 の答えを場面で選ぶ) と、`kapi` の `gfx2_session_info`・`gfx2_submit` (受けた枚を控える)・`gfx2_lock`・`gfx2_unlock`・`sys_time_now` (検査が進める時計)。`gfx2_video_create`・`gfx2_video_free` は主記憶の代役。**実物と同じ断り方をさせる**: `gfx2_submit` は `rop` ≠ 0 で、`gfx2_draw_ident` は `sgen` = 0 で、`sndl_pump` は装置を開いていない時に INVAL。
### 8-2 素材
bars.m1v・av.mpg・ashort.mpg・vshort.mpg。作り方と中身は tests/support/fixtures/media/README.md。av.mpg の最初の PTS は、音 47,018・絵 48,000。
### 8-3 場面 (値は作り方から。ハッシュは使わない。絵は代役が受けた枚か面から、下の帯の平均の明るさと、上の 3 本の縞の色を見る)
1. (5a) bars.m1v、8 bit の画面、CPU の道: `shown` = 30・`dropped` = 0。出た順に k = 0〜29 (明るさ 40 + 6k ± 4)、最後の枚の下の帯が 214 ± 4 (§2-3 の ① ②)。縞は赤・緑・青の順 (番号を 216 色の表で戻して、主な成分が合う)。出た時刻の間は 33.3 ms (± 代役の時計の刻み)。音の装置は開かない (`sndl_pump` が呼ばれれば INVAL で落ちる)。`-i` 相当: `MPEG-1`・64×48・30,000・長さ 0。
2. (5a) 遅れ: 時計を 1 枚ごとに 50 ms 進める → `dropped` > 0、出た絵の k は増える一方、I と P (k = 0・3・6・9・12・15・18・21・24・27・29) は全部出る。
3. (5a) 止める・再開 (音なしの時計): 止めている間は枚が増えず、再開後に 30 枚で終わる。頭へ送る (`media_seek(0)`) と k = 0 からもう一度出る。
4. (5b) bars.m1v、16 bit の画面で `check` = 1 が NV12 に HW: 代役の面の Y の帯が 40 + 6k、色の行は Cb・Cr が交互で、赤の縞が (90, 240) ± 6。面は 3 枚を順に使う。同じ画面で HW を断らせると、枚の画素が下位のバイトからの RGB565。`MEDIA_NOVIDEO` は NOSYS。
5. (6) av.mpg: PCM 44,928 フレーム・1 kHz (音は 1 秒ぶんで残りは無音。上昇交差 1,000 ± 3)、絵 30 枚が k の順。各絵が出た時の音の時計が 10.9 + 33.3k ms 以上で、その差が 40 ms 以内 (22 枚目以降も見る)。`MPEG-PS`・`MP2`・長さ 700〜1,100 ms。
6. (6) ashort.mpg: 音 23,040 フレームの後も絵 30 枚が出て終わる (時計が音から `sys_time_now` へ移る)。vshort.mpg: 絵 15 枚の後も音 44,928 フレームが出て終わる。
7. (6) av.mpg を `MEDIA_NOAUDIO`: 絵 30 枚、声は作られない。`MEDIA_NOVIDEO`: 音だけ、`gfx2_submit` は 0 回。時計を 2 秒飛ばす → 次の I の絵 (k = 12 か 24) から出て、その間の絵は `dropped` に入る。
8. (7b) av.mpg を 2 本つなぎ、2 本目の PTS が 0.1 秒戻る物と 60 秒先へ跳ぶ物: 絵 60 枚が順に出て飛ばし 0。音つきの再生中に止めると絵が増えない。
- **変異 2 本**: ① ML/md_plm.c の §2-3 ② の「`frame_backward` を返す」を外す → 場面 1 の `shown` = 30。② ML/unit.c の「印の pts があればそれを使う」を外す → 場面 5 の 22 枚目以降の時刻。
### 8-4 受入 (両機種で同じ手順。利用者の入口から。長い素材は置かない)
1. (5) `mplay -i a.m1v` の行。`mplay a.m1v` (352×240・29.97 枚/秒・1.15 Mbps・30 秒、`testsrc2` で作る) が全画面に出て、縦横比が 4:3、終わると元の文字の画面に戻り `echo $?` が 0。GUI の端末からも同じで、終わると GUI に戻る。
2. (5) 空白で止まり、再開で続く。q で戻る。`mplay a.m1v b.wav` で、動画の後の曲の間は画面が黒く、終わると戻る。`gfxdiag overlay` の `route` と合わせて、どの道で出たかを記録 (Ra266 = GeForce、G4 = Rage 128、NP21/W)。
3. (5) 1 枚の時間: 30 秒の素材の全体の時間 (外から測る) と `dropped` の文の枚数。MD §7 の表を実測に書き換える。CPU の道も 1 台で見る (Ra266 を `GFX=trident` か NP21/W の Cirrus)。
4. (6) 1 秒ごとに白く光って 1 kHz が鳴る 60 秒の .mpg で、最後まで光と音がずれない。音が 5 秒短い物・絵が 5 秒短い物が終わって 0。`-a` は画面を替えずに鳴り、`-v` は音なしで出る。↑ ↓ が効く。

## 9. 未確認
| # | 未確認 | 確かめる所 |
|---|---|---|
| 1 | 1 枚の時間の内訳 (§2-2・§7 は PC の実測に倍率を掛けた物)。MD §7 の Trident と NP21/W の直しの後 | 受入 3・4 |
| 2 | CUI で入った時の hal_emu・GeForce・Trident の色数 (§3-5) | 5a の受入 (どちらでも同じ道に着く) |
| 3 | 画面への HOSTDATA 1 件 (640×480) の時間 | 5a の実機 |
| 4 | 8 bit の画面で番号 16〜231 を書き換えた後、文字の画面に戻った時の色 | 5a の実機 |
| 5 | `--gc-sections` 後の pl_mpeg の大きさ、mplay.bin の増え | 5a のビルド |
| 8 | 市販の VCD から取った .mpg (音と絵の始まりのずれ、PTS の跳び) | 受入 4 の後 |
