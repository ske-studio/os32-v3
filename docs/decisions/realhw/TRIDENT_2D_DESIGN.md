# Trident 9682 の使っていない 2D の機能を GFX2 につなぐ — 詳細設計 (動画の回路を除く)

> 状態: **現行 (2027-01-01)** — 設計は確定、TH-1〜TH-3 のコードは実装済み、2D の実機の確かめ待ち。既定の mask は 31 のまま。段の状態は票 TASK_TRIDENT_DRIVER が持つ。動画の回路は [TRIDENT_OVERLAY_DESIGN](TRIDENT_OVERLAY_DESIGN.md)。
> 発端: ユーザー 2026-12-31「トライデントの未使用機能をHALに接続」。

略号: T = sys/dev/video/trident、H = sys/hal/gfx/v2、手本 = xf86-video-trident 1.3.8 (MIT/X) の src/trident_accel.c。【確】= コードか手本で確かめた、【見】= 見積もり、【未】= 未確認。
前提: 前景 1 本・協調切替・故障への手当てなし・前の版との互換なし・整数だけ・GFX2 の口と KAPI は増やさない・ほかの装置は変えない・絵は HAL の SW と画素一致。

## 0. 決めた形
- A の 5 つは T の中だけで受ける (H は 0 行、カーネルの像は増えない)。受ける口は今の `check_native`・`run_native` と、v1 の後端の `vsync` の欄。
- 回路を使う・使わないは `settings.ge` の bit で分ける (565 = 32、柄 = 64 `TRI_GE_PATTERN`、鍵 = 128。切れた線は線の bit 8・16 のまま)。**既定は 31、全機能の試験は `tri ge mask 255`**。柄 (64) は既定に入れず、mask で指定した時だけ使う。565 (32) と鍵 (128) は、実機の結果を見て 1 つずつ決める。
- 16 bit (pitch 2048) で 2D の控え V と動画の塊は同時に入らない。動画の層が場所を確かめる時と取る時に V を RAM へ引いて返す (2 行)。塊がある間、16 bit の V は確保が入らずに SW になり、8 bit は両方入る。
- 層が受けるのは元の絵の幅が 384 以下の動画だけで ([TRIDENT_OVERLAY_DESIGN](TRIDENT_OVERLAY_DESIGN.md))、高さ 713 までなら 32 を立てても 2 面が入る。640×480・720×480 は CPU の道で出す。2 面が入らない大きさは 1 面で開く (§3)。
- 実機で画素を比べる入口として gfxdiag に項目 `ge` を足す。16 bit の巻き (`gfx2_draw_scroll`) が SW になる事は受け入れる。
- 効き目の見込み【見】: 16 bit の塗り・窓の移動・線は「RAM に描いて行書き (約 26 KB/ms、全画面 614 KB で約 24 ms)」が回路の塗りと写しに替わる。窓の中身を出す道は書く量が同じで、確定の写しのぶん少し遅くなり得る (8 bit の今と同じ形)。柄・鍵は今の使い手が 0、切れた線は窓が端にかかる時だけ、帰線は速さでなく同期。
- B の 2 つは既定に入れない。(6) は bit 256 で試す。(7) は元の面を VRAM に残せないので、測りだけで採らない見込み。

## 1. 実物の確認 (bit の行のほかは、TH-1 を作る前のコード)
| 項目 | 実物【確】 | 設計への効き |
|---|---|---|
| 低層 | T/accel.c に `tri_fill`・`tri_copy_direction`・`tri_copy` (transparent・key つき)・`tri_line_setup`・`tri_line`・`tri_pattern_upload(d, rows[8], &off)`・`tri_pattern(d, s, off, x, y, w, h, fg, bg(-1 = 透明), rop 番号)`・`tri_sync`・`tri_clear_sync`・`tri_rop_index` | 列は作り直さず呼ぶ。柄の 2 つは製品から初めて呼ぶ |
| 今の分岐 | T/trident_draw.c `check_native`: 柄なしの FILL、同じ DRAW の COPY (鍵なし / 単一 SRCKEY で `skey.v == skey.x` かつ全 1 未満)、両端が clip の中の LINE (`line_inside`)。`settings.ge` の bit が立ち `v_get` が通れば HW | SRCKEY と 565 の枝は入っている。足すのは柄の枝と線の条件 |
| bit | T/trident.h: 1 BASE・2 FILL・4 COPY・8 LINE_HV・16 LINE_BRES・32 D565・64 PATTERN・128 SRCKEY。`TRI_GE_ALL` は 255、`TRI_GE_DEFAULT` は 31 | 256 からは INVAL |
| 柄の状態 | H/submit.c: 走査 1 で `pattern` の kind・fg・bg が決まり (中身はまだ)、走査 2 で SET_PATTERN が中身を入れてから `run_native` が呼ばれる。`ex->pat` は同じ実体を指す | check は kind・色だけ見る。run で `mono[8]` を読む |
| 柄の画素 | H/gfx2_sw.h `gfx2_pattern_pixel`: 位相は面の座標の下位 3 bit、行 = `mono[y & 7]`、左端 = bit 7、透明は bg.x の TRANSPARENT | 手本の `HARDWARE_PATTERN_SCREEN_ORIGIN`・`BIT_ORDER_IN_BYTE_MSBFIRST` と同じ向き。V の頭は 8 行境界 (`v_get` の整列 pitch×8) |
| ROP | H/plan_actual.c `fields`: FILL・LINE は P と D だけの 16 種、鍵つき COPY は SRCCOPY だけ | 柄の塗りも `pattern_rop` の 16 種で全部受かる |
| 線 | H/sw_line.c: 始点を含み終点を除く major 個。進みは lib/gfx2_pixel.h `gfx2_px_step` (error > 0 で短い方へ)。T の `v_line` は回路の初めの値を `2×minor − major − 1` で渡す (Ra266 で 160 例一致) | 切れた線は同じ進みを途中から始める |
| 帰線の口 | sys/include/gfx_hal.h `GfxBackend.vsync(head, after, deadline, *seen)`。H/v1_shim.c `shim_vblank_wait` がそのまま渡す。**v1 の後端で埋めている装置は無い** (Trident は NOSYS)。T/video.c `trident_wait_vblank` は VGA の状態ビットの立ち上がりを 1 回待つ (期限なし)。DPMS の今の値を T は覚えていない | 欄を 1 つ埋め、DPMS の値を 1 欄覚える |
| 565 | T/mode_640.c `tri_mode_prepare` と T/backend_trident.c の仮の pitch: bit 1 と 32 で 16 bit の pitch が 1280 → 2048、GE を初期化 | 既定の 1 行。表示 983,040 B + 柄 + カーソル = 1,001,472 B、残り 1,095,680 B。V (983,040 B) を取ると動画は入らない |
| 巻き | T/trident_draw.c `mirror_new` は高さ 2 倍の鏡 (16 bit・pitch 2048 で 1,920 KiB)。入らなければ NOSPC で H/display.c `gfx_hardware_scroll` が SW の巻き | 16 bit の巻きは HW → SW になる (受け入れる。使い手は gfxdiag だけ) |
| 実機で画素を比べる入口 | `gfx2_ge` は廃止済み (U138)。`tri cpu32` の鍵つきの写しは結果を読まず、RAM 退避の構成では回らない。gfxdiag に 2D の比べは無い | gfxdiag に `ge` を足す (§6・§7) |
| 使い手 | 描画ライブラリ (os32_gfx2_draw) に柄の塗りの入口は無い (F_PAT は生の `gfx2_submit` だけ)。同じ面の鍵つき copy は `gfx2_draw_copy` で出せる | 柄と鍵は今の製品の使い手 0 |

sol の一覧と違った所: (a) bit 64 が無かった (TH-1 で足した)。(b) 帰線は「期限・世代」の仕組みが要らず約 16 行。(c) libos32gui の字は窓の面 (主記憶) に描くので MONO の加速は効かない。DRAW に字を描くのは gshell の枠の字 (userland/gshell/src/text.rs) と全画面のアプリだけ。(d) 切れた線は式を起こさず SW の進みを回すだけで約 15 行。(e) 別の面の COPY は、今の SW の道が元の行をそのまま V へ書いているので、一時面へ上げて GE で写す形は必ず今より遅い。

## 2. A の 5 つ
### 2-1 RGB565 (bit 32。既定に入れるかは実機の結果で決める)
- 既定にする時に変える行: T/trident.h `TRI_GE_DEFAULT` に `TRI_GE_D565`。コードの枝は今のまま。
- 受ける条件: 16 bit の画面で、今の 8 bit と同じ (FILL 16 ROP、同じ DRAW の COPY、LINE、確定の V → 表示)。32 bit は今のとおり SW。
- 同期・画素: 今の列のまま。色は `ge_replicate` が 16 bit を 2 つ並べる。実機の画素は 2026-12-22 に合格、絵の目視が残り。
- SW に落ちる時: V が取れない (巻きの鏡が先にある、動画の塊があって入らない §3)。
- 動画の塊の入り方 (残り 1,095,680 B): 352×240 の 2 面 337,920 B は入る。層が受ける幅 384 以下は、高さ 713 まで 2 面で入る。640×480・720×480 の大きさは 1 面しか入らない (pitch 1280 なら 2 面) が、幅の条件で層には来ない。

### 2-2 8×8 単色の柄の塗り (bit 64。既定に入れない)
| 項目 | 形 |
|---|---|
| 受ける条件 | FILL、flags が F_PAT (+ CLIP)、`ex->pat->kind == 1`、`accel.pattern.allocated`、`fg.v` が画素の幅に収まる、bg は透明か幅に収まる (幅を越える bg は -1 と紛れるので SW)。ROP は 16 種 |
| レジスタの列 | 手本 `TridentSetupForMono8x8PatternFill` → `TridentSubsequentMono8x8PatternFillRect` の順 = 今の `tri_pattern` (FCOLOUR → BCOLOUR (透明は ~fg と DRAWFLAG の bit 12) → DRAWFLAG = PAT2SCR \| PATMONO → PATLOC = 番地 ÷ 64 → FMIX → DEST → DIM → BLT → `tri_sync`) |
| 呼ぶ物 | `run_native` の FILL の枝で `ex->pat` があれば `tri_pattern_upload(d, p->mono, &off)` → `tri_pattern(d, &t->v, off, r.x, r.y, r.w, r.h, p->fg.v, 透明 ? -1 : p->bg.v, tri_rop_index(op->rop, false))`。毎回上げる (覚えを持たない) |
| 変える行 | T/trident.h: enum と `TRI_GE_ALL` に 64。`check_native` に枝 1 つ。`run_native` に枝 1 つ。T/accel.c `tri_pattern_upload` の 8 回の 1 バイト書きを、行 0〜3・4〜7 を下位から詰めた 2 語の `trident_write32` に (U204。置かれるバイトは同じ) |
| SW に落ちる | 色柄 (kind 2)、柄の置き場が取れていない、色が幅の外、bit 64 が落ちている、V が無い |
| 同期 | 上げる前に `tri_pattern_upload` の頭の `tri_sync` (回路が止まってから LFB へ書く)、塗りの出口で `tri_sync`。足す待ちは無い |
| 画素一致 | 位相: 回路は画面の原点合わせ。V の頭が 8 行境界、x は面の x と同じなので `(x & 7, y & 7)` が SW と合う。clip で欠けても矩形の座標で決まるのでずれない。行 k = k バイト目、左 = bit 7。透明は bit 0 の画素に触らない |

### 2-3 同じ面の単一の色鍵の COPY (bit 128。既定に入れるかは実機の結果で決める)
- 既定にする時に変える行: `TRI_GE_DEFAULT` に `TRI_GE_SRCKEY`。枝は今のまま (`check_native` の SRCKEY の枝、`run_native` の `tri_copy(…, key, op->skey.v)` と直後の `tri_sync`)。
- 受ける条件: 同じ DRAW、flags が SRCKEY (+ CLIP)、`skey.v == skey.x`、全 1 未満、ROP は SRCCOPY (H が保証)。範囲鍵・全 1・DSTKEY・両鍵・別の面は SW。
- 列: 手本 `TridentSetupForScreenToScreenCopy` (OPERMODE \| DST_ENABLE → CKEY → DRAWFLAG → FMIX) → `TridentSubsequentScreenToScreenCopy` = 今の `tri_copy`。出口は `tri_clear_sync`、その後の `tri_sync` が OPERMODE を戻す (次の鍵なしの写しに鍵を残さない)。
- 鍵の向き: SW (H/sw_ckey.c) は「元の画素が鍵と同じなら書かない」。手本の名前は DST_ENABLE (Destination Transparency) だが XAA の約束は元の色の透過。**実機の向きは未確認**【未】。逆だった時は bit を既定に入れない (向きの表は作らない)。重なりは今と同じに向きを選ぶ。

### 2-4 帰線待ちを後端の `vsync` の欄へ
```c
/* T/backend_trident.c。tri_hal_dpms は成功した時に device.dpms = state を覚える (欄は T/trident.h、0 = ON) */
static int tri_hal_vsync(u8 head, u32 after, u32 deadline, u32 *seen)
{
    static u32 count;                                   /* 待った回数。割り込みは使わない */
    if (head) return OS32_ERR_INVAL;
    if (!device.screen_ready) return OS32_ERR_NOSYS;
    if (count == after) {                               /* Rage 128 の r128_vblank_wait と同じ約束 */
        if (device.dpms != TRI_DPMS_ON) return OS32_ERR_TIMEOUT;
        if (trident_wait_vblank(&device)) return OS32_ERR_IO;
        ++count;
    }
    *seen = count; return 0;
}   /* trident_backend_ops に .vsync = tri_hal_vsync */
```
- 誰が待つか: `gfx2_vblank_wait` を呼んだ前景のアプリだけ (今は `gfxmode vblank` と `gfx2_draw_vblank`)。確定 (present)・GUI の描画には入れない。動画の層は、起動して最初の reset で 2 回だけ待ち、絵を替える時は待たない。装置の巻きは毎回 1 回待つ。どちらも `trident_wait_vblank` を自分で呼ぶ。
- 前景の占有: 状態ビットを読み続ける輪で、最長 1 こま (約 17 ms)。初めの `gfx2_draw_vblank` は 2 こま。割り込みは開いたまま。前景 1 本なので譲らない。期限 (deadline) は見ない (ON の間は必ず来る。時計は読まない)。
- DPMS が ON でない時: 輪に入らず TIMEOUT を返す (同期を止めた時に状態ビットが動くかは 9682 で未確認)。覚えた値を変えるのは `tri_hal_dpms` だけ。

### 2-5 端が切れた線
| 項目 | 形 |
|---|---|
| 受ける条件 | LINE、flags は CLIP だけ、`major ≤ 1023` (回路の誤差の欄 12 bit 符号つきに `2×major` が収まる。輪の上限も兼ねる)。両端が clip の中という条件 (`line_inside`) は外す。bit は今の 8 (軸平行)・16 (斜め) |
| 始点と長さ | `v_line` の中で SW と同じ `gfx2_px_line_init`・`gfx2_px_step` を回す (画素には触らない、足し算だけ): clip に入るまで進めて (x0, y0) と、その時の `l.error` = e0 を取る。続けて clip を出るまで数えて len と最後の画素 (x1, y1)。len が 0 なら何もしない |
| 呼ぶ物 | `tri_line_setup` は今のまま。`tri_line(d, &t->v, x0, y0, l.major, l.minor, e0 − l.minor, len, octant, 0, 0)` (切れていない線では e0 = 2×minor − major で今と同じ値)。軸平行は `tri_line` の中の矩形の枝が len と向きで受ける |
| 列 | 手本 `TridentSetupForSolidLine` → `TridentSubsequentSolidBresenhamLine` / `…HorVertLine` = 今の `tri_line`。変えない |
| 変える行 | `check_native` の線の条件、`v_line` (引数に clip、返す矩形は (x0, y0)〜(x1, y1) の外接)、`line_inside` を消して「clip の中か」の小さい関数に |
| SW に落ちる | major が 1024 以上、bit が落ちている、V が無い |
| 画素一致 | 進みは SW の関数そのものなので、同点 (error = 0) と終点を除く決まりは切れても同じ。線は単調なので clip の中の画素は 1 続き。誤差の初めの値が今まで実機で出した範囲 (±640) を越える (±2046 まで) ので、切れた斜線は実機で比べる【未】 |

## 3. V と動画の層の取り合い
| 順 | 起こる事 | 関数 |
|---|---|---|
| 1 | mplay が画面を黒く塗って確定する (os32-userland/userland/lib/media/vout.c `vout_open`。check より先) | 16 bit では `v_get` が V を取り、黒は V に入る (全面が「V が新しい」) |
| 2 | 層が入るかを確かめる (絵つきの check) | T/layer_video.c `tri_layer_check` → T/video.c `tri_video_layer_fits`。`layer_ready` の早い戻りの後に `trident_draw_drop(d, true)`: 全面 614,400 B を 4 バイトずつ 153,600 回読んで RAM へ引き (`v_pull`)、同期の結びと塊を返す。その後に試しの確保 |
| 3 | 層が塊を取る | `tri_layer_prepare` → `tri_video_layer_open`。`tri_video_stop(d, true)` の後・`video_allocate` の前に `trident_draw_drop(d, true)` (2 と 3 の間に描かれて V が戻っていた時のため。無ければ何もしない) |
| 4 | 再生中の 2D | 条件は足さない。16 bit は `v_get` の `tri_vram_alloc` が入らずに失敗 → NOSUPPORT → HAL の SW が RAM に描き、確定は RAM → 表示の行書き。8 bit と、小さい絵で両方入る時は今のとおり回路 |
| 5 | 層を閉じる・モード替え・終了 | 今ある `tri_video_stop(d, true)` が結びと塊を返す。次の該当の命令で `v_get` が V を取り直し、RAM の像 614,400 B を 1 回上げる |
- 足すのは 2 行 (2 と 3、TH-2)。深さで分けない。旗・見回り・再試行は持たない。手放しと取り直しの時間は実測が無い (§7 の測り 2)。
- **1 面で開く形** (TH-3、実装済み)。`struct tri_video_state` の `u8 faces` が面の数を持つ:
  - `tri_video_layer_fits`: 2 面ぶんの試しが入らなければ 1 面ぶん (`layer_pitch(w) * h`) を試す。
  - `tri_video_layer_open`: 2 面ぶんの `video_allocate` が入らなければ 1 面ぶんで取り、`faces` に 2 か 1 を覚える。結ぶ面の高さと bytes は `faces` 倍。
  - `tri_video_layer_frame`: 次の面は `(face ^ 1) & (faces - 1)` (1 面なら常に 0)。出ている面へ書くので、書いている間は上下で新旧が混ざり得る。番地の書きは同じ値になるだけなのでそのまま。
  - `layer_ready`・`tri_layer_check`・`tri_layer_display`・`tri_video_stop` は変えない。

## 4. caps の申告と、動きが変わる使い手
- sys/platform/pc98/gfx_selector.c の Trident の行: **A では変えない** (`native_hw` は命令ごとの bit で、FILL・COPY・LINE は立っている。565・柄・鍵・切れた線は命令の中の条件)。B(6) を採る時だけ `GFX2_CAP2D(GFX2_OP_MONO)` を足す。帰線は表でなく後端の欄。
- `gfx2_check_actual` の答えが SW → HW になる命令: 16 bit の FILL・同じ面の COPY・LINE、同じ面の単一鍵の COPY、端の切れた LINE。柄つきは今も今後も問い合わせられない (H が空の柄で計画して INVAL)。

| 使い手 | 変わる事 |
|---|---|
| GUI (gshell) 16 bit | 塗り・枠・窓の移動の写し・× の線が回路、確定が V → 表示の写し。窓の中身 (主記憶の面 → DRAW) は SW のまま (書く量は同じ、確定の写しが足される) |
| GUI 8 bit | 画面や clip の端で切れる線が回路に。ほかは同じ |
| gfxdiag | `scroll` は 16 bit で「device」→「copy」(鏡が入らない)。8 bit は同じ。ほかの項目の絵は同じ |
| gfxmode | `vblank` が NOSYS → 1 秒の回数を出す。`test 16`・`set 16` は pitch 2048 の画面 |
| os32_gfx2 のアプリ | `gfx2_draw_vblank` が効く。同じ面の鍵つき `gfx2_draw_copy`・はみ出す `gfx2_draw_line` が回路に。`gfx2_draw_flip` は NOSYS のまま |
| mplay | 16 bit に替えた後の黒塗りが回路。動画の層の間、16 bit の 2D は SW (§3)。640×480・720×480 など元の幅が 384 を超える絵は、mask によらず CPU の道。CPU の道の時、V が取れれば絵を V へ書いて回路で確定する (書く量は今と同じ、確定の写しのぶん遅くなり得る【未】) |

## 5. B の 2 つ (試してから決める)
| | 試す時の最小の形 | 採る線 / 採らない線 |
|---|---|---|
| (6) MONO の小さい字 | bit 256 (既定に入れない)。`check_native`: DRAW 宛の MONO、幅・高さ 16 以下、色が幅に収まる。`run_native`: 8×8 の升ごと (最大 4 升) に、字の 8 行を升の位相へ回した 8 バイトを作り `tri_pattern_upload` → `tri_pattern` (ROP は PATCOPY、背景は bg か透明)。字の行は `ex->cpu`・`ex->cpu_pitch` から。約 40 行 + 台の場面 | 得は「回路で塗った帯の上の字で、V からの読み戻し (`v_pull`) が要らなくなる」事だけ。台で、塗った帯に 8×16 の字 40 個を描く場面の LFB の読みが 0、バスの出入り (LFB の語 + レジスタ) が SW の 0.7 倍以下。かつ実機で Start メニューと窓の題の絵が同じ。どちらか欠けたら入れない (bit ごと消す) |
| (7) 別の面からの COPY | コードは書かない。測りだけ: 同じ大きさの「V → 表示の回路の写し」と「RAM → 表示の行書き」の時間 (§7 の測り 1 で `tri ge mask` の 4 を落として比べる) | 回路の写しが行書きの 3 倍以上速くなければ採らない。速くても、元の面を VRAM に残して使い回すには H に面の書き換えの印が要る (今は無い) ので別の票。毎回上げる形は今より必ず遅いので作らない |

## 6. ファイルごとの変更
| ファイル | 中身 | 行【見】 |
|---|---|---|
| T/trident.h | bit 64、`TRI_GE_ALL`、`TRI_GE_DEFAULT` (TH-3)、`dpms` の欄、`faces` の欄 (TH-3) | +5 |
| T/trident_draw.c | 柄の枝 2 つ、線の条件と `v_line` | +31 |
| T/accel.c | `tri_pattern_upload` を 2 語に | ±6 |
| T/backend_trident.c | `tri_hal_vsync`、`tri_hal_dpms` の 1 行、表の 1 行 | +17 |
| T/video.c | `tri_video_layer_fits`・`tri_video_layer_open` に `trident_draw_drop` の 2 行 (TH-2)、1 面で開く形 (TH-3) | +9 |
| tests/support/fixtures/gfx2/trident_ge_fake.c | 柄の BLT (PAT2SCR・PATMONO・透明・PATLOC) | +22 |
| tests/support/fixtures/gfx2/gfx2_trident_ge.c、tests/gfx/gfx2_trident_ge.py | 柄の場面 (位相 8 通り・透明・1 束に柄 2 つ・色柄は SW)、線の「切れたら SW」の期待を HW に、mask 255 の回。mask 63 以上の回に動画の場面: 塗って V を取る → check で V が返り RAM が正 → 開く → 16 bit の 2D は SW → 閉じると HW に戻る、16 bit・pitch 2048 で 352×240 は 2 面・720×480 は 1 面で HW (TH-3。層の場面は tests/support/fixtures/gfx2/gfx2_trident_layer.c にあるので、16 bit の mode を通せる方の台に置く) | +95 |
| tests/support/fixtures/gfx2/gfx2_trident_draw.c | 16 bit の pitch 1280 の期待 3 か所を 2048 に、帰線待ちの場面 (0 と seen の増え、DPMS 切で TIMEOUT) | +14 |
| tests/support/fixtures/gfx2/tri_cui.c | 「64 は INVAL」を 256 に | ±1 |
| tests/registry.toml | 下の変異、`gfx2_trident_ge` の expect・limits の文 | — |
| userland/system/gfxdiag.c | 項目 `ge`: 柄 (生の `gfx2_submit`)・同じ面の鍵つき copy・切れた線を、DRAW と同じ形式の主記憶の面に出して読み比べ、PASS / FAIL と座標を出す。8 bit と 16 bit | +70 |
| docs | TRIDENT_GE_DESIGN の §2・§5・§7-1、票 TASK_TRIDENT_DRIVER、本書を docs/decisions/realhw へ。32 を既定にする時に TRIDENT_OVERLAY_DESIGN の「16 bit の空き」と「2D の控えは触らない」の記述を今の形 (V を返す、2 面が入らなければ 1 面) に直す | +20 |
- 部品の大きさ【見】: trident.mod +0.5 KiB 前後、カーネルの像 0、gfxdiag +0.6 KiB。段の始めと終わりに size を測る。
- 触る既存の検査 (os32-touched-checks で引いた): `gfx2_trident_ge`・`gfx2_trident_draw`・`tri_cui`・`gfx2_trident_layer`・`gfx2_trident_route`・`gfx2_handoff_devices`・`gfx2_candidate_window`・`gfx2_layer_dac`・`gfx2_layer_park`・`gfx2_layer_module_inputs`・`ra266_bwce`・`gfx2_r1_retired`、gfxdiag に触る時は `gfx2_gfxdiag_image`・`diag_wait`。週次専用は `kdebug_display`・`trident_sync` (PM に報告)。構造の検査は CI。
- **目印がずれる変異 (id はそのまま、old・new を書き直す)**: `v_line` の呼び出しを書き換えるので `tri_ge_length`・`tri_ge_error`・`tri_ge_error_minus`・`tri_ge_doubled` の 4 本。`tri_ge_inside` は相手 (`line_inside`) が消えるので「clip に入るまで進める輪を止める」へ向け直す。`tri_ge_ymaj`・`tri_ge_key_sync`・`tri_ge_key_range`・`tri_ge_clip`・`tri_ge_stale`・`tri_draw_hw` の文字列は残す (同じ文字列を新しい行に書かない)。
- **新しい変異 2 本** (登録検査は足さない): `tri_ge_pat_rows` = 柄の 2 語目に行 0〜3 を入れる → 「FAIL GE pattern」。`tri_ge_video_yield` = `tri_video_layer_open` の `trident_draw_drop` を外す → 層が塊を取れない → 「FAIL GE video」。

## 7. 受入
- PC の台 (今ある fake GE): 上の場面と変異。NP21/W には Trident が無いので、エミュレータは「ほかの後端の GUI が今のとおり」の 1 回だけ。
- 実機 Ra266 (KDEBUG の像、`gfxmode trident` → 再起動)。遠隔とカメラでできる順:

| # | 入口 | 見る事 |
|---|---|---|
| 1 | `tri ge mask 255` が rc=0、`tri ge mask 31` で前の道に戻る | bit の受け口 |
| 2 | GUI 8 bit: 窓・端末・窓を画面の端から出して動かす・Start・hello_gfx | 今と同じ絵 (切れた線を含む) |
| 3 | `gfxmode set 16` → GUI: 同じ項目 + カーソルの形・子のアプリの往復 → CUI へ戻る | 絵が同じ、98 の文字が化けない |
| 4 | `gfxmode test 16` | 565 の色の帯が正しい |
| 5 | `gfxmode vblank` | 1 秒の回数が画面の垂直周波数 ±1 |
| 6 | `gfxdiag scroll` を 8 bit と 16 bit で | 絵が同じ。表示は device / copy |
| 7 | `gfxdiag ge` を 8・16 bit、mask 255 と 63 で | 柄・鍵・切れた線が全部 PASS。鍵の向きが逆なら FAIL が出る |
| 8 | mplay: 16 bit で 352×240 を 1 本、続けて 2 本、Esc | 絵が出る、終わった後の GUI の窓の移動が今と同じ |
| 9 | mplay で 720×480 を mask 31 と 63 で | 元の幅が 384 を超えるので CPU の道になり、絵が正しく出る |
- 効き目の測り (3 つ)。bit 1 と 32 はモードを決める時にしか見ないので、どれも毎回「CUI で `tri ge mask` → GUI に入り直す」:
  1. 16 bit の GUI の端末で `time cat <長い文>` を mask 31・63・59 (4 を落とす) で。窓の中身の道が遅くならない事 (±10 %) と、B(7) の線。
  2. mplay の 352×240 を mask 31 と 63 で: 「飛ばした枚数」と、開く時の V の読み戻し (614,400 B) の時間 (計時つきの mplay の内訳)。
  3. mplay の 720×480 を mask 31 と 63 で (どちらも CPU の道): 出せた枚数。32 を既定にするか決める前に測る。
- 柄 (64) は、通っても既定に入れない。565 (32) と鍵 (128) は、通った物を見て 1 つずつ既定に入れるか決める。合わない機能は bit を外し、TRIDENT_GE_DESIGN §2 のその行を「作らない (実機の不一致)」にする。

## 8. 段・読む節
| 段 | 中身 | 長さ | 読む節 |
|---|---|---|---|
| TH-1 | §2-2・2-4・2-5 と bit 64、台の場面・変異 `tri_ge_pat_rows`・目印の書き直し。既定は 31 のまま | 1 日 | §1・§2・§6、TRIDENT_GE_DESIGN §3・§6、T/trident_draw.c・T/accel.c、スキル os32-test-basis |
| TH-2 | §3 の 2 行と台の場面・変異 `tri_ge_video_yield`、gfxdiag の `ge`。動画の層が main に入った後 | 半日 | §3・§6、TRIDENT_OVERLAY_DESIGN、T/video.c の層の 3 関数・T/layer_video.c |
| TH-3 | 1 面で開く形と台の場面 → 実機 (§7、測り 3 を先に) → 565 と鍵を既定に入れるか決める (入れる時は `TRI_GE_DEFAULT` の 1 行と、565 なら 16 bit の pitch の固定 3 か所)、文書 | 1 日 | §3・§7、スキル os32-realhw-check |
| TH-4 | B(6) の試し (採らなければ何も残さない) | 半日 | §5 |

### 未確認
- 実機: 柄の位相と bit の順、透明の柄、鍵の向き、切れた斜線の誤差の値 (±640 の外)、565 の絵の目視、pitch 2048 で動画の回路が映る事。
- V の手放し (読み 153,600 回)・取り直しの実時間、回路の写しの速さ (どこにも実測が無い)。
- 既定の mask で 16 bit を通す台の固定が gfx2_trident_draw の 3 か所のほかに無いか (実装で触った検査を回して確かめる)。
