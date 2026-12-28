# hal-emu: CPU に残る仕事を装置に回す — 設計

> 状態: **設計 (段 1a・1b・2a・2b・3a・3b・4〜7 は実装済み、8 は未実装)**。今のドライバの設計は [HAL_EMU_DESIGN](HAL_EMU_DESIGN.md)、記録の意味は [GFX3D_RECORDS](GFX3D_RECORDS.md)、HAL の口は [HAL_V2_DESIGN](HAL_V2_DESIGN.md)。
> 短い名: H = `sys/platform/pc98/video/`、V = `sys/hal/gfx/v2/`、G = `userland/lib/g3d/`。装置 = NP21/W (ai-debug フォーク) の hal-emu。増量は全部見込みで、測っていない。

## 1. 形

- 回す仕事: 3D の 256 色変換、動画の色変換と拡大縮小、MPEG の復号、カーソルと映像の重ね合わせ、頂点の写し、頂点の変換と照明、残りの 2D。
- GeForce・Rage 128 のドライバは変えない。受けない物は今と同じ NOSYS で、今の道を通る。
- 足す公開の物は、拡張の番号 10 と記録 1 つ (§5)、36 の `lang` 2 と `vs_version` 2 (§8)。KAPI の関数は増えない。
- 装置の命令は OUT から戻った時に終わっている。だから作業域は命令ごとに使い回せて、待ちも要らない。
- カーネルは float を計算しない。後端は bit のまま写す。

| 残る CPU の仕事 | 理由 |
|---|---|
| 動画の I420・YV12・双 3 次・色補正、RGB565 と ARGB8888 の先 | 装置に無いか、書く値が合わない |
| 3D の FLAT・texture 2 枚・index の展開 | 装置の FLAT は色を取る頂点が違う。2 枚目の texture は無い |
| 斜めの線、一部の bit だけの書込み、形式の変わる COPY (565 → 8 以外)、HOSTDATA・READBACK | 丸めが違う、命令が無い、または同じ量を先に写す事になる |
| 画面が先の ALPHA | 中核の `dense_output` が外す。画面が先の DSTKEY と両方の鍵を使う COPY は中核が 3 つの写しに分ける |
| mipmap の縮小 | texture を作る時の 1 回だけ |

## 2. メモリ

起動時の予約と作業域は今と同じ (`min(RAM の 1/4, 64 MiB)` の末尾 64 KiB)。作業域は 3D の列・ガンマ・256 色の組・MONO と ROP4 の bit・柄の表が命令ごとに使い捨てる。予約が 16 MiB の時、heap は 16,320 KiB。

| 場面 (heap から取る物) | 量 |
|---|---|
| 640×480 の 256 色、3D 全画面: 裏 0.3、T 0.6、P 0.3 × 2、頂点 0.25 (MiB) | 約 1.8 MiB |
| 640×480 の 32 bit、動画: 表示 1.2、裏 1.2 | 約 2.4 MiB (NV12 と packet は heap の外の主記憶) |
| 1024×768 の 32 bit、3D 全画面: 表示 3、裏 3、T 3、P 3 × 2、頂点 0.25 | 約 15.25 MiB。残り約 0.6 MiB が texture |

- 動画の作業の面は固定で持たず、呼出しの中だけ heap から借りる (§4)。常の費用は 0。
- RAM が 64 MB に満たない機械では予約が 1/4 になる。入らない時は、どの段も NOSYS か NOSPC から今の道へ戻る。

## 3. 3D の 256 色変換

### 3.1 色の組 (H `hal_emu_v2.c`)
`u32 he_palette_pa(const u32 *pal)` は 256 色 (1024 byte) を作業域の頭に写し、その番地を返す。装置が 256 色から変換表を作り、同じ色なら使い回す (旗 `HE_PALETTE`)。選ぶ色は RGB565 を 8 bit に広げた値に一番近い物、同じ距離なら小さい番号で、`gfx2_px_quantize` と同じ。

### 3.2 COPY 565 → 8 (H `hal_emu_v2.c`)
- `check` の COPY に足す: 元が RGB565 で `usable`、先が INDEX8、`rop` = SRCCOPY、柄なし、旗は CLIP だけ。planemask は今の判定のまま。
- `emit`: 下を `he_send`。flags は `HE_PALETTE`。XRGB8888 の元は CPU の絵と違うので受けない。

| 欄 | 値 (`r` = `ex->clip`、`x = r->x − o->dx`、`y = r->y − o->dy`) |
|---|---|
| op, fmt, w, h | 40 (`HE_COPY_INDEX8`), RGB565, `r->w`, `r->h` |
| dst, dp | `he_surf_pa(先) + r->y × 先の pitch + r->x`、先の pitch |
| src, sp | `he_surf_pa(元) + (o->sy + y) × 元の pitch + (o->sx + x) × 2`、元の pitch |
| aux | `he_palette_pa(ex->pal)` |

- `HE_CAP_NEED` に 4 (動画)・512 (表引き)・0x1000 (標本の旗)・0x2000 (表を装置が作る) を足す。前の版の装置のための分岐は作らない。

### 3.3 ライブラリ (G `g3d_list.c`、`struct G3D` に `index_hw`)
`planes` の INDEX8 の枝の頭に、`d->route != 0` の時だけ次を足す。T と Z は今と同じく先に作る。
1. 画面の大きさが面と同じなら、INDEX8 の `GX_USAGE_SCANOUT` を 2 枚作る。両方できて `can_download(d, present_sid[0])` が 0 なら `flip = index_hw = 1` で終わる。
2. だめなら `drop_present` し、`present_sid` と `flip` を 0 に戻す。INDEX8 の `GX_USAGE_REUSE` を 1 枚作り、`can_download` が 0 なら `index_hw = 1` で終わる。
3. だめならまた返し、今の `middle_plane` → CPU 用の P の順に入る。
- 1 と 2 で次へ進むのは INVAL・NOSYS・NOSPC の時だけ。ほかのエラーは返す。`drop_present` は消した欄 (`mid`・`mid_sid`・`line`・`line_sid`) も 0 に戻す。
- `index_hw` の時、M も `lut` も作らない (`mid_sid` が 0 なので今の条件のまま)。
- `finish`: `index_hw` なら `g3d_e_flush` → `download(d, d->present_sid[d->back])` を `gfx2_submit` して返す。38 の COPY は形式の違う面を断るので使わない。
- `g3d_e_read`: `index_hw` なら `g3d_e_flush` の後、`output(d)` の代わりに `color_sid` を lock・unlock する。形式は今と同じ `d->fmt`。
- `g3d_e_frame`・`g3d_e_present` は今のまま (P の sid を返す、flip か写し)。

画素の道: mode を設定した全画面は T → P (変換) → flip。起動直後の既定のモードでは走査の面の番号が無く flip が断られるので、T → P → 裏 → 表示。窓は T → P → 窓の面 → 裏 → 表示。どれも CPU は画素に触らない。

## 4. 動画の色変換と拡大縮小 (拡張 7)

H `hal_emu_video.c` (新)。`int he_video_check(const struct gfx2_exec *)` と `he_video_emit`。`hal_emu_v2.c` の `check`・`emit` が `ext->rec->code == GFX2_EXT_VIDEO_BLIT` の時に呼ぶ。

**check** (1 つでも外れたら NOSYS)
- `fmt` が YUY2・UYVY・NV12、`correct` 0、`filter` が 0・1・2 (無し・最近傍・双線形)。
- 元と先の面の pool が VRAM か SYSMEM (GART は物理番地が続かない)。
- `src.w`・`src.h`・`target.w`・`target.h` が 1〜4096。`src.x`・`src.w` が偶数、NV12 は `src.y`・`src.h` も偶数。
- 先が XRGB8888 か INDEX8。面の pitch は 65535 以下。
- 直に書けない時 (下) は、作業の面を `gfx2_heap_alloc` で試しに借りて、すぐ `gfx2_heap_free` する。入らなければ NOSYS。
- `ex->clip` の幅か高さが 0 なら、能力の照会なので target の全体として扱う。番地は計算しない。

**emit**: `VIDEO_BLIT` = `{28, flags, fmt, dst, dp, w = target.w, h = target.h, src, sp, sw = src.w, sh = src.h, aux, arg}`
- `fmt` は OS32 の番号と同じ (1・2・5)。`flags` は標本の旗 0x40、双線形なら 8 も立てる。
- `src` = `he_surf_pa(面 0) + src.y × pitch + src.x × (NV12 なら 1、ほかは 2)`、`sp` = 面 0 の pitch。
- NV12: `aux` = `he_surf_pa(面 1) + src.y / 2 × pitch + src.x`、`arg` = 面 1 の pitch。
- **直に書く**: 先が XRGB8888 で clip が target と同じ時。`dst` = 先の面の target の左上、`dp` = 先の pitch。これで終わり。
- **作業の面を通す**: ほかの時。pitch = `(target.w × 4 + 63) & ~63`、大きさ = pitch × `target.h` を heap から借りる (align は 4096)。
  1. target の全体を作業の面へ VIDEO_BLIT。
  2. clip の矩形だけを先へ写す。元 = 作業の面 + `(clip.y − target.y) × pitch + (clip.x − target.x) × 4`。先が XRGB8888 なら `HE_COPY`、INDEX8 なら `HE_COPY_INDEX8` (fmt = XRGB8888、旗 `HE_PALETTE`、aux = 色の組)。
  3. 途中で失敗しても作業の面を返してから、その値を返す。
- heap は `gfx2_adapter_get(先の面->adapter)->heap`。INDEX8 の色は `gfx2_session_colors` で引く (`ex->pal` は空)。
- dirty は中核が付ける。

**絵**: 拡大縮小の標本は HAL の決まりと同じ画素の中心。256 色の先は 565 に切り捨てた値の最近色で、CPU の道と違う画素が出る。XRGB8888 の上位 byte は 0 になる (色ではない)。

**`gfxdiag video`**: check の戻りは 1 と 2 を受ける (今は 1 だけ)。32 bit の画面の画素は下位 24 bit で比べる。

## 5. MPEG の復号 (拡張 10)

可変長符号・逆量子化・動き補償を全部装置に任せる。FFmpeg の入っていない装置は START が NOSYS を返す。

### 5.1 公開の物 (`os32_gfx2.h`・`os32_gfx2_video.h`、Rust の写し `gfx2.rs`・`gfx2_video.rs`)
    #define GFX2_EXT_VIDEO_DECODE 10u
    typedef struct { GFX2_ExtHeader h; unsigned long action, codec; GFX2_VideoRef packet;
                     unsigned long offset, length; GFX2_VideoFrame dst; } GFX2_VideoDecode;   /* 68 byte */
    action: 1 START  2 INPUT  3 OUTPUT  4 DRAIN  5 RESET      codec: 1 MPEG-1  2 MPEG-2 (START だけ、ほかは 0)

アプリは `gfx2_extended(a, ag, &rec.h)` で直に呼ぶ。戻り: 0 = 済み (OUTPUT なら 1 枚書いた)、1 = 入力が要る、2 = 終わり、負 = エラー。復号器は 1 つで、START は前の状態を置き換える。だから終了の時の後始末は無い。

### 5.2 中核
- V `extended.c`: `command_bytes` に大きさを足し、範囲の判定の前に番号 10 を `gfx2_ext_video_decode` へ渡す。`gfx2_ext_caps` には足さない (有無は START の戻りで分かる)。
- V `video_ext.c` に `gfx2_ext_video_decode(caller, a, cmd)`:
  1. 記録を写す。番号・大きさ・action・codec が違えば INVAL。`a->be->decode` が NULL なら NOSYS。
  2. INPUT: packet を `gfx2_surf_get` で引く。別名・別の adapter・BUFFER でない・SYSMEM でない・`length` が 1〜4 MiB の外・`offset + length` が面の外なら INVAL。世代違いは STALE、lock 中は BUSY。`video_begin(s, GFX2_CPU_R)` → hook → `gfx2_cpu_end`。
  3. OUTPUT: `dst` は NV12 だけ。`video_plan_input` で面を確かめ、走査中の面は BUSY。2 面を `video_begin(s, GFX2_CPU_W)` → hook → `gfx2_cpu_end`。
  4. 写した記録の sid は束と同じく「ref の番号 + 1」に直し、`struct gfx2_ext_ref` の列を渡す。
- `sys/hal/gfx/gfx_hal2.h` の表の末尾に `int (*decode)(void *, const GFX2_VideoDecode *, const struct gfx2_ext_ref *)`。NULL = 出来ない。`GFX_HAL2_ABI` を 3 にする。emit に載せないのは、emit の失敗が装置の喪失として扱われ「入力待ち」を返せないため。

### 5.3 後端
- H `hal_emu.c`: `he_send` を、生の状態を返す `u32 he_send_raw(struct he_cmd)` と、今の変換をする `he_send` に分ける。
- H `hal_emu_video.c` の `he_video_decode`: 64 byte の `he_decode {version 1, bytes 64, action, codec, packet, length, pts 0, 0, NV12, width, height}` を static (64 byte 境界) に作り、`{.op = 36, .src = V2P(記録)}` を出す。
  - codec は 1 → 16、2 → 32。action の番号は同じ。
  - NV12 の面ごとに番地、pitch、`bytes` = (行数 − 1) × pitch + 幅。UV の行数は半分。面が VRAM・SYSMEM でなければ NOSYS。
  - 状態の訳: 0 → 0、6 → 1、8 → 2、3 → NOSYS、4 → BUSY、7 → NOSPC、9 → INVAL、ほか → IO。

### 5.4 使い方の約束
- packet は開始符号を含む 1 枚ぶん。最初の 1 枚は sequence header から。
- 入れた数と出る数は 1 対 1 でない (前方参照だけの動画でも 1 枚遅れる)。**INPUT 1 回ごとに、OUTPUT を「入力待ち」が返るまで繰り返す**。出し残しがあると次の INPUT は BUSY になる。
- 最後は DRAIN の後、OUTPUT を「終わり」が返るまで。

## 6. SimpleMPEG

色変換と復号がアプリの中にあるので、アプリを直す。

### 6.1 32 bit の画面 (`video.c`・`simplempeg.c`)
- dither を「指定なし・bayer・off」の 3 つで持つ。**指定なし = 装置を優先、`-dither` を書いた時 = 今の 256 色の道**。装置が使えない時の指定なしは今と同じ bayer。使い方の文にこの違いを 1 行足す。
- `video_open`: 指定なしの時、`gfx2_ext_caps(GFX2_VIDEO_CAP(BLIT, NV12, NEAREST))` の `now_hw` が 1 で `gfx2_draw_mode_pick({640, 480, 32})` が 0 なら、`gfx2_draw_mode` で替えて screen を取り直し `v->rgb = 1`。外れたら画面を替えずに今の道。NV12 の面はその後に作る。
  - 途中で SW に落ちても同じ絵が出るので、元の mode へは戻さない (32 bit の画面なら SW も描ける)。
  - `gfx2_video_blit` の引数: `f` = 復号面、`src` = `{0, 0, d->width, d->height}` (面は 16 の倍数なので大きい事がある)、`target` = `v->rect`、op = BLIT、filter = NEAREST。
  - `v->rgb` ならパレットの保存と設定をしない。余白の塗りは `GX_COLOR_ARGB` の黒。
- `video_decode`: MPEG の束の後、`v->rgb` なら lock の前で `gfx2_video_blit` して返す。`video_present`: `v->rgb` なら `gfx2_draw_put` だけ飛ばす。初回の全面の present と `dest` の交替は同じ。
- 閉じた後の画面は、今ある `gfx2_draw_close` の戻しに任せる。

### 6.2 復号 (`stream.c`・`mpeg2.c`・`video.c`・`simplempeg.c`)
- `stream_packet(s, dst, cap)`: 今ある `Stream` から 1 枚ぶんを `dst` へ書き、長さを返す (終わりは 0)。slice の後に slice でも B7 でもない開始符号が来たら 1 枚の終わり。その符号は `s->code` に残り、次の packet の頭に `00 00 01 符号` を書く。
- `video_open` を最初の復号の前に移す (大きさは `decoder_open` で分かる)。`v->rgb` なら START。0 なら SYSMEM の BUFFER を 512 KiB 1 枚作り `v->hwdec = 1`、ファイルを頭へ戻して `stream_open` し直す。NOSYS なら今の MPEG_BLOCK の道。ほかの負はエラー。
- `video_next(v, d)`: 入れた後なら OUTPUT (先は `surfaces[dest]`) → 0 = 1 枚できた、2 = 終わり、1 = 次を入れる。次は BUFFER を lock して `stream_packet`、unlock して INPUT、長さが 0 なら DRAIN。
- 時計の起点は出した枚数 (`d->frames` を `video_next` が数える)。`-loop` は頭へ戻す所で START を出し直す。
- 残る CPU の仕事はファイルの読みと開始符号の走査。画素と係数には触らない。

## 7. カーソルと重ね合わせ

H `hal_emu_layer.c` (新) の `const struct layer_io he_layers` を `gfx_backend_hal_emu` の `.layers` に置く。`bind`・`unbind`・`release` は何もしない。`prepare` は `device_res` に種類の印 (カーソル 1、映像 2) を書いて 0。`display` は `issued = 1` にする。

- **カーソル (`kind` 1)**
  - check: 画像があり (`cursor.n`)、幅と高さが 64 以下、`x`・`y` が −32768〜32767 なら HW、ほかは SW。
  - display: 前に送った `cursor.pfn` (static の控え) と違えば `CURSOR_IMAGE {src = pfn << 12, sp = w × 4, w, h}`。続けて `CURSOR_MOVE {sw = x, sh = y}`、`CURSOR_SHOW {arg = visible}`。
  - stop: `CURSOR_SHOW 0` と、控えを 0 に。
  - 装置は 32 bit で重ねるので、256 色の画面では縁が今より滑らかになる。
- **映像 (`kind` 0)**
  - check: 形式 YUY2・UYVY・NV12、最近傍か双線形、target が全部画面の中 (`box` と `params.target` が同じ)、大きさと偶数の条件は §4 と同じ、面が VRAM か SYSMEM、鍵なしか「画面が XRGB8888 の時の先の鍵」。`frame[0]` が NULL なら能力の照会なので、形式と拡大の種類だけで答える。
  - 256 色と 565 の画面の鍵は、装置が変換した後の色を比べるので受けない。
  - display: `OVERLAY {op 29, dst = target.x, dp = target.y, w, h, src, sp, sw, sh, aux, arg}`。元の番地と旗は §4 と同じ。鍵があれば旗 2 と `bg` = 鍵の下位 24 bit。
  - stop: `OVERLAY_OFF` (30)。装置は表示のたびに元の面を読む。面は中核が借りたまま持つ。
- `gfx_selector.c` の hal-emu の行: `overlay_fmt` = bit 1・2・5、`overlay_filter` = bit 1・2。
- SW のカーソルが見えている間 flip は断られるので、カーソルが HW になると GUI の全画面の flip も通る。

## 8. 頂点

### 8.1 頂点の面
頂点を束に埋めず、ライブラリが主記憶の面に書き、装置がそこを直に読む。GART は 1 頁ずつ取り物理番地が続かないので、CPU から直に書ける hal-emu の VRAM に置く。
- H `hal_emu_v2.c` の `layout`: `SHAPE_BUFFER` なら、段 1・align 64・bytes を 64 に切り上げて 0。形式の判定の前に置く。
- H `hal_emu_3d.c`: `supported` の 34 は n = 4・stride 32 のまま、`a[0].sid` があってもよい。`paint` の頂点の番地は、sid があれば `he_surf_pa(gfx2_ext_surf(x, sid)) + a[0].offset + first × 32`、無ければ今の式。並びと範囲は中核が見ている。
- G: `struct G3D` に `vb_n` (頂点の面の枚数)。GART がある機種は 4、下の試しが通れば 1、ほかは 0。
  - `prepare` の `planes` の後、`route` があり `gart_bytes` が 0 なら、VRAM の BUFFER を `VB_BYTES` で 1 枚作り、`TARGET (T・Z)・VERTEX (その sid、32 byte の 4 属性)・DRAW (三角形 1 つ)` の束を check = 1 で出す。2 なら `vb_n = 1`。ほかと、NOSYS・NOSPC・INVAL は面を返して `vb_n = 0`。
  - `draw_chunk` の面を使う条件と `inline_size` は `gart_bytes` でなく `vb_n`。巡回の `& 3` は `% vb_n` (0 の時は触らない)。1 枚なら、満杯で束を出し、同じ面の頭から書き直す。装置は同期なので安全。
  - index を面に置く条件は `gart_bytes` のまま。中核は VRAM の index を断るので、hal-emu では今と同じく展開する。`g3d_e_texture` も変えない。

### 8.2 変換と照明 (装置の CAPS の 0x800。`HE_CAP_NEED` に足し、無い装置のための分岐は作らない)
- **中核** V `ext_list.c` の 36: `lang` 2 は、`stage` 1・語 0 個・`sid` 0・大きさが頭だけ・`vs_version` 2 の時だけ 0。`vs_version` が 2 でなければ NOSYS。ほかの `lang` の判定は同じ。
- **後端の能力**: `he_3d_caps(GFX2_Caps *)` が `vs_version` 2・`max_vp_const` 34 を足す。`vs_version` 2 は「lang 2 だけ」の意味で、`g3d_open` の PROGRAM と `gfxdiag` は 1 を求めるので今と同じ。
- **定数 (37)**: 1 つの記録で `first` 0、`count` = 10 + 3 × 光の数。

| 番号 | 中身 (float 4 つ) |
|---|---|
| 0〜3 / 4〜6 | mvp の行 / mv の上 3 行 |
| 7 / 8 / 9 | 材質の ambient / diffuse / specular (w = `power`) |
| 10 + 3j から 3 本 | 位置と kind (0.0 か 1.0) / 色と range / ambient と 0 |

- **頂点 (34)**: 属性 4 つ、同じ sid、stride 44。slot 0 = F32 × 3 (+0)、2 = F32 × 3 (+12)、3 = BGRA8 (+24)、8 = F32 × 2 (+28)。`G3D_Vertex` の並びのまま。
- **後端** H `hal_emu_3d.c`:
  - `supported`: 36 は `lang` 0 か 2。37 は `first` 0・`count` 10〜34・`(count − 10) % 3 == 0`。34 は 32 byte か上の 44 byte。
  - `struct scene` に最後の 37 と `tl_dirty`。TARGET・RASTER・PROGRAM・CONSTANT の後と、送った後に立てる。
  - `paint`: `lang` 2 で、37 が無い・44 byte でないなら NOSYS。`tl_dirty` なら `TRANSFORM` (記録 36、40 + 16 × count byte) を STATE・TEXTURE の後に出す。窓は 33 の `vx`〜`vh`、`vw` が 0 か 33 が無ければ描き先の全体。`nlight` = `(count − 10) / 3`、`power` = 9 番の w の bit、続けて 37 の値を全部そのまま。
  - 描きは `DRAW_TL` (記録 37、48 byte) = 今の DRAW + stride 44。頂点の番地の式は §8.1 で stride を 44 にした物。空きの見積りは STATE 84 + TEXTURE 152 + TRANSFORM 584 + DRAW_TL 48。
- **ライブラリ** G:
  - `g3d_e_draw` の引数の検査の後、`route` が FIXED・`vs_version` 2・`vb_n` あり・FLAT でない・`tx[1].sid` が 0 なら、CPU の計算をせず `g3d_e_draw_model` (新) へ。ほかは今の道。
  - 分割の輪は `g3d_e_draw_tlv` と共用する。`struct draw_source` の頂点を `const void *` にし、stride 44 の時は `y_bias` を足さず 44 byte を写す。1 回の上限は `min(6000, VB_BYTES / stride)`。
  - `struct G3D` に `tl_on` と `tl_dirty`。順は「`room` (36・37・34・32 の分) → `vertex_space` → `tl_on` が 0 なら 36 の lang 2 → `tl_dirty` なら 37 → 34 → 32」。`vertex_space` が束を出し直す事があるので、36 と 37 は必ずその後に置く。
  - `begin` は `tl_on = 0`・`tl_dirty = 1`。`g3d_e_matrix`・`g3d_e_lights` は `tl_dirty = 1`。`g3d_e_state` の PROGRAM の stage 1 は `tl_on = 0`。
  - 変換済みの頂点を描く時、`tl_on` なら先に 36 の lang 0 を出して `tl_on = 0`。
  - **FLAT** (`g3d_list.c` だけ。条件は全部 `caps.vs_version == 2`)。装置の FLAT は色を取る頂点が違うので使わず、ライブラリが図形ごとに最後の頂点の色を写し、滑らかな塗りで送る。後端は 33 の FLAT を今と同じ NOSYS で断る。
    - `emit`: RASTER なら、束へ写した方の `flags` から `GFX2_RS_FLAT` を落とす。`d->rs` は変えない。`g3d_e_state` の即時の送出も `begin` の再送もここを通るので、直すのは 1 か所。
    - `struct draw_source` に `flat` を足す。0 = 今のまま、ほかは元の `prim`。
    - `g3d_e_draw_tlv`: 個数の検査と CPU の道の分岐の後、`group` を使う前に、`d->rs.flags` に FLAT があれば次をする。`prim` が 3 か 8 以上なら NOSYS (後端が今も断る物)。ほかは `flat = prim`、`size = g3d_size(prim)`、`group = size`、`prim` = size が 3 なら 5、ほかは size。元が 4・6・7 なら `count = (count − size + 1) × size`。`src.prim` は新しい `prim`、`src.indexed` は 0。後の分割の輪は変えない。
    - `draw_chunk`: `flat` があれば、図形ごとに 1 回だけ `g3d_primitive(flat, …, at)` で頂点の番号を求める (k 番目の図形は、`flat == prim` なら `k × size`、ほかは `k` から)。位置は `at[j]`、色と鏡面は `at[size − 1]` の頂点から写す。`start` は `group` の倍数なので、図形は束をまたがない。帯の奇数番の入れ替えと扇の中心は `g3d_primitive` が持つ。
    - 通常の描き (`g3d_e_draw`): FLAT なら §8.2 の条件で `g3d_e_draw_model` へ行かず、今の CPU の道が照明・色の写し・切り落としをして `g3d_e_draw_tlv` へ渡す。そこでもう一度写しても、図形の中の色はもう同じなので値は変わらない。入口は分けない。
  - **36 の切り替え** (FLAT でも滑らかでも同じ):
    - 変換済みの頂点: 「`room` → `vertex_space` → `tl_on` なら 36 の lang 0 を出して `tl_on = 0` → 34 → 32」。`vertex_space` が束を出し直した時は `begin` が `tl_on = 0` にするので、36 は要らない。36 の頭の大きさは、`vs_version` 2 の時だけ `draw_chunk` の `fixed` に入れ、`room` と、埋め込みの頂点の残りの計算の両方で使う。
    - 装置の変換: 上の「36 の lang 2 → 37 → 34 → 32」のまま。
    - FLAT の付け外しは `tl_on` にも `tl_dirty` にも触らない。33 は開いている束に入る (束が閉じている時と、空きが無く出し直した時は、次の `begin` が最新の 33 を送る)。窓の変わりは後端の `tl_dirty` が拾う。行列と光も FLAT の間に変われば `tl_dirty` が立ち、次に装置で変換する時に送る。
  - 戻り値: FLAT である事を理由にした NOSYS は、`prim` 3・8〜10 のほかには無い。ほかは滑らかな時と同じ。
  - ほかの装置: GeForce は `vs_version` 1、Rage 128 と CPU の道は 0 なので、FLAT は 33 に残り、束は今と変わらない。
  - 後端: 同じ束で 36 の lang 0 を挟んでも最後の 37 を覚えておき、36 で立てた `tl_dirty` で次の `DRAW_TL` の前に `TRANSFORM` を出し直す。ライブラリは 37 を送り直さない。
- 絵: 丸めと切り落としの後の補間が違うので、辺と色で少し差が出る。3D は機種の間で画素の一致を求めていない。

### 8.3 GeForce
後端は頂点プログラム (`lang` 1) と定数を受けるので、変えるのはライブラリだけ。`vs_version` 1 で `route` が FIXED の時、光の数に合わせた頂点プログラムを `g3d_asm` の文から作り、定数は §8.2 と同じ並び、33 の `scale`・`translate` を窓から埋め、頂点は GART に置く。固定の fragment と組めるか、光 8 個で命令の数に収まるかは確かめていない。段 8 の頭で小さい束を check に掛けて決め、だめなら CPU のまま終える。

## 9. 残りの 2D

H `hal_emu_2d.c` (新) の `he_2d_check`・`he_2d_emit`。`hal_emu_v2.c` の今の判定が NOSYS にする物だけがここへ来る。面は `usable`、planemask は全部、各辺 4096 以下。元と先が同じ面なら STRETCH・ALPHA は受けず、ROP4 は同じ pitch の時だけ。

| 命令 | 受ける条件 (旗は CLIP のほか、書いた物だけ) | 訳 |
|---|---|---|
| FILL + 柄 | 透明の柄でない (rop が元に依る物は HAL が INVAL で断る) | 柄を送り、`COPY` を src = dst、旗 `HE_ROP`、arg = rop |
| COPY + 柄 | 同じ形式、透明の柄でない、鍵なし | 柄を送り、`COPY`、旗 `HE_ROP` |
| COPY + DSTKEY | `dkey.v == dkey.x`、柄なし (rop が CC 以外と FILL の DSTKEY は HAL が INVAL で断るので、来ない) | 旗 2、`bg` = `dkey.v` |
| STRETCH | 同じ形式、FILTER・鍵・柄なし、clip が先の全体、倍率は自由 | `STRETCH {sw, sh}`、旗 0x40 |
| MONO | `(clip.x − dx) % 8 == 0` | bit を作業域へ、入る行数ごとに写して `MONO`。`fg`・`bg`、透明なら旗 16 |
| ROP4 | 同じ形式、`(clip.x − dx) % 8 == 0`、透明の柄でない、mask の全体が 64 KiB に入る | 柄があれば柄を、無くて rop が柄に依る時は `fg` の 1 色を先に送り、mask を作業域へ写して `ROP4 {aux = mask, sw = mask の pitch, arg = rop}` |
| ALPHA | 両方 ARGB8888、`ALPHA_PIXEL`、`fg.x & 255` が 255、等倍 | `ALPHA`。丸めで ±1 の差が出る (`exact` は元から外れている) |
| LINE | 水平か垂直 | 終点を除いた画素の矩形を clip で切り、`FILL` (rop が F0 でなければ `HE_ROP`) |

- 柄: 64 語を作業域の頭に作り、`PATTERN {op 10, src}`。装置は矩形の左上から、HAL は画面の座標から数えるので `表[j × 8 + i] = 柄((clip.x + i) & 7, (clip.y + j) & 7)`。値は `gfx2_pattern_pixel` と同じ。装置は写しを持つので、送った後の作業域は使ってよい。
- LINE の矩形: 右へ `[dx, sx)`、左へ `[sx + 1, dx + 1)`。縦も同じ。長さ 0 は何も出さずに 0。
- `he_2d_caps()` が STRETCH・MONO・ROP4・ALPHA・LINE の bit を返し、`caps2d_hw` に足す。
- 小さい文字も装置の方が速い (手元の NP21/W、8×16 の 1 文字で 0.8 ms、共通の CPU の道は 1.0 ms)。
- **標本の旗** (`HE_CENTER` 0x40): 動画・映像・STRETCH に、いつも付ける。画素の中心で標本を取り、HAL の決まりと合う。

## 10. 段

装置は NP21/W フォークの ba53bdb 以後 (FFmpeg 入りの exe、頂点の変換と照明、標本の旗、色の組からの表引き) を使う。FFmpeg の入っていない exe では段 3 の復号だけが使えない。

| 段 | 読む節 | 触るファイル | 増量の見込み (圧縮後) | 確かめ方 (NP21/W) |
|---|---|---|---|---|
| 1a 土台と COPY | 2・3.1・3.2・8.1 の layout・5.3 の `he_send_raw` | H `hal_emu.h`・`hal_emu.c`・`hal_emu_v2.c`、`pc98-devices.mk`。`hal_emu_video.c`・`hal_emu_layer.c`・`hal_emu_2d.c` を NOSYS (層は SW) の本体で置き、振り分けと `he_3d_caps`・`he_2d_caps` の呼出しもここで入れる | 1.2 KB | `gfxdiag surface`・GUI が前と同じ |
| 1b 3D の 256 色 | 3.3 | G `g3d_list.c`・`g3d_int.h` | ライブラリだけ | 1a と一緒に、256 色の `g3ddemo -t` を全画面と窓で。絵が前と同じ、時間が減る |
| 2a 動画 | 4 | H `hal_emu_video.c`、`gfxdiag.c` | 0.9 KB | `gfxdiag video` を 256 色と 32 bit で |
| 2b SimpleMPEG の 32 bit | 6.1 | SimpleMPEG のリポジトリだけ | 0 | 320×240 と 640×480、3 本の動画。`-dither bayer` で前の絵。終了の後の画面。GUI からも |
| 3a 復号の口 | 5 | `os32_gfx2.h`・`os32_gfx2_video.h`・Rust の写し、`gfx_hal2.h`、V `extended.c`・`video_ext.c`、H `hal_emu_video.c`・`hal_emu_v2.c` | 1.0 KB | 3b と一緒に |
| 3b SimpleMPEG の復号 | 5.4・6.2 | SimpleMPEG のリポジトリだけ | 0 | 3 本の動画が最後まで出る。`-loop`。FFmpeg の無い exe で 2b の道 |
| 4 カーソルと映像 | 7 | H `hal_emu_layer.c`・`hal_emu.c` (`.layers` の 1 行)、`gfx_selector.c` | 0.9 KB | GUI でマウスを動かす・窓の上を通す・全画面との行き来、`gfxdiag overlay` |
| 5 頂点の面 | 8.1 | H `hal_emu_3d.c`、G `g3d_list.c`・`g3d_int.h` | 0.2 KB | `g3ddemo -t`、`gfxdiag 3d` |
| 6 変換と照明 | 8.2 | H `hal_emu.h`・`hal_emu_3d.c`、V `ext_list.c`、G `g3d_tl.c`・`g3d_list.c`・`g3d_int.h` | 0.7 KB | `g3ddemo` の絵を CPU の道と見比べる。使い捨ての変更で、滑らか → FLAT → 滑らか、FLAT の帯・扇・index 付き、末尾の色と鏡面が違う折れ線、展開後に 6000 頂点を超える帯を CPU の道と見比べる |
| 7 残りの 2D | 9 | H `hal_emu_2d.c` | 1.4 KB | GUI の一通り、`gfxdiag surface` |
| 8 GeForce の頂点 | 8.3 | G だけ | 0 | 実機の `g3ddemo` |

- **並べ方**: 1a と 1b は同時に出せる。1a の後は 4 列が並ぶ。動画 2a → 3a、SimpleMPEG 2b → 3b (2b は 2a と同時に書ける。確かめは 2a の後、3b の確かめは 3a の後)、画面 4 → 7、頂点 (1b の後) 5 → 6 → 8。6 のコードは装置の注文を待たずに書ける。
- 効く順は 1 → 2 → 3 → 4 → 5 → 6 → 7 → 8。
- 増量の合計は約 6.3 KB の見込み。2HD の起動 FD の空きは今 約 75 KB、下限は 64 KB。段ごとに空きを見て、68 KB を切ったら次の段の前に止めて知らせる。
- 検査は足さない。組む物の一覧 (`pc98-devices.mk`、`build_sources`・`src_owner`) と、ずれた変異の目印だけ合わせる。G・V・公開のヘッダに触る段 (1b・3a・5・6・8) は PowerMac も組む。
- 文書: 段ごとに `docs/design/drivers/video/pc98/hal_emu.md` の「まだ無い物」と能力の説明、段 3a と 6 で GFX3D_RECORDS と HAL_V2_DESIGN の番号と hook を直す。

## 11. 未確認

- 実行の全部。特に、段ごとの速さ、256 色の走査の面 2 枚の flip、T から 2D の COPY を直に出す道。
- 復号: FFmpeg 入りの exe での動き、SYSMEM の BUFFER をアプリが lock して書く道 (今の利用者は無い)。
- 32 bit の画面から閉じた後に元の画面へ戻る事 (コードでは戻す仕組みがある)。
- 装置の照明と CPU の道の差の大きさ。増量の見込みの全部。
