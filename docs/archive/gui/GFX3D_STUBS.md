# 3D の残りの段の関数の一覧 (U163)

> 状態: **確定**。 GeForce は割り込みと定期の見回りを使わない形に変えた (2026-12-29)。本文の割り込みの説明 (`vblank_irq`、NOTIFY、`drain`) は書いた時の物で、今の形は [layers.md](../../design/drivers/video/geforce/layers.md) が正。

やり方は [POLICY_DEV §1](../../POLICY_DEV.md)、段と設計は [GFX3D_DESIGN](../../decisions/gui/GFX3D_DESIGN.md) (1 冊目)・[GFX3D_RECORDS](../../decisions/gui/GFX3D_RECORDS.md) (3d)・[GFX3D_GEFORCE](../../decisions/gui/GFX3D_GEFORCE.md) (3g、§4)・[GFX3D_LIB](../../decisions/gui/GFX3D_LIB.md) (3l、§7)。
スタブを置いた後の残りは `git grep -n 'STUB(' -- sys userland sdk` で出す。**この表の「今」の欄は直さない** (置く前の状態)。宣言を変えた段は、この表の行も同じ差分で直す。113 から後ろは、スタブの段の後に足した行。

- 略: V/ = `sys/hal/gfx/v2/`、GF/ = `sys/dev/video/geforce/`、R/ = `sys/dev/video/rage128/`、U/ = `userland/lib/gfx/v2/`、L/ = `userland/lib/g3d/`。
- 「名は案」と「引数は案」は、全部このまま採る。
- `gfx2_draw_head`・`gfx2_draw_vblank`・`gfx2_draw_gamma`・`gfx2_draw_dpms` の呼び手は `gfxmodes` (L6 が足し、X2 の受入で使う)。

## 0. スタブの置き方の決まり (この一覧の前提)

1. **1 関数 = 1 段。** 2 つの段が書く関数は、後の段の分を別の関数に分けた。
2. **呼び手が条件を見てから呼ぶ。** 例: `gf3d_check` は 36 の lang が 1 の時だけ `gf3d_program_check` を呼ぶ。だからスタブは条件を見ずに NOSYS を返すだけで正しい。
3. **呼び出しの行は、呼び手の段が足す。** スタブの段は宣言と本体だけを置く。口の表・振り分け・能力の答えには何もつながない。**書く段は、`STUB(` の付いた実体をその場所で本物に替える** (2 つ目の実体を作らない。既にある呼び出しの行を足し直さない)。
4. スタブの答え: 検査・聞く関数 = NOSYS。`ext` の `emit` に当たる関数 = IO (gfx_hal2.h の注記「ext の時は 0 か IO だけ」)。void = 何もしない。`*_caps` = 何も書かない。
5. 例外は 3 つ: `gfx2_ext_list_mpeg` の答えは INVAL (1 冊目 §4.1「C5b まで束の中の 6 は INVAL」)。`gfx2_mpeg_macroblocks` は型と一緒に C5b が置く。Rage の 11 本と g3d の分は、置ける段が別。

## 1. 表

### 1.1 中核 (21 本)

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 1 | `static inline const GFX2_ExtHeader *gfx2_ext_next(const struct gfx2_ext *x, const GFX2_ExtHeader *p);` | V/gfx2_3d.h | C3a | `gfx2_ext_list_prepare` (C3a)、`gf3d_check`・`gf3d_emit` (G1b)、`r128_3d_check`・`r128_3d_emit` (R8a) | NULL | 宣言だけ |
| 2 | `static inline void gfx2_3d_apply(struct gfx2_3d_state *, const GFX2_ExtHeader *);` | V/gfx2_3d.h | C3a | 1 と同じ | 何もしない | 宣言だけ |
| 3 | `static inline u32 gfx2_ext_index(const struct gfx2_ext_ref *r, u32 off, u32 bits);` | V/gfx2_3d.h | C3a | `gfx2_ext_list_prepare` (C3a、手順 4)、`gf3d_draw` (G3、index を命令に埋める) | 0 | 宣言だけ |
| 4 | `static inline void gfx2_3d_ref_size(const struct gfx2_ext *x, const GFX2_3dRef *r, u32 *w, u32 *h);` | V/gfx2_3d.h | C3a | `gfx2_3d_rect` (C3a)、`gfx2_ext_list_prepare` (C3a、38 の大きさと COPY の矩形)、`gf3d_target` (G2)、`r128_3d_emit` (R8a) | `*w = *h = 0` | まだ無い |
| 5 | `static inline int gfx2_3d_rect(const struct gfx2_ext *x, const struct gfx2_3d_state *st, int clear, struct gfx2_rect *out);` | V/gfx2_3d.h | C3a | `gf3d_walk` (G1b)、`gf3d_clear`・`gf3d_target` (G2)、`gf3d_fragment_upload` (G5b)、`r128_3d_emit` (R8a)、`r128_3d_draw` (R8b) | 0 (空) | まだ無い |
| 6 | `u32 gfx2_fmt_bytes(u32 fmt);` | V/surface.c (宣言 V/gfx2_int.h) | C3a | `linear_layout` (surface.c、C3a が表をここへ移す)、`gfx2_ext_list_prepare` (C3a) | 0 | まだ無い (表は `linear_layout` の中の static) |
| 7 | `int gfx2_ext_list_prepare(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *cmd, struct gfx2_ext *out);` 名は案 | V/ext_list.c (新) | C3a (手順 1〜4) | `gfx2_ext_list` (C3b) | NOSYS | まだ無い |
| 8 | `int gfx2_ext_list(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *cmd);` | V/ext_list.c (宣言 V/extended.h) | C3b (手順 5〜8、NOSYS と 0 を HOW に直す) | `gfx2_extended_for` (C3b) | NOSYS | まだ無い |
| 9 | `int gfx2_fence_commit_refs(struct gfx2_adapter *, u32 f, const struct gfx2_ext_ref *, u32 n);` | V/fence.c | C3b | `gfx2_ext_list` (C3b)、`gfx2_ext_single` (C5a) | NOSYS | 宣言だけ |
| 10 | `void gfx2_fence_commit_fail_refs(struct gfx2_adapter *, u32 f, const struct gfx2_ext_ref *, u32 n, int rc);` | V/fence.c | C3b | 9 と同じ | 何もしない | 宣言だけ |
| 11 | `void gfx2_ext_owner_exit(u32 owner);` | V/owner_release.c | C3b (query の持ち主を 0 に) | `gfx2_owner_release` (C3b) | 何もしない | 宣言だけ |
| 12 | `int overlay_route(struct layer_head *, const GFX2_VideoOverlaySet *, const struct video_plan *, u32 *how, u32 *blit);` | V/overlay.c (宣言 V/layer_private.h) | C4a (装置の層・CPU の 2 つの道)。C4b が `blit` を足す | `set_video`・`gfx2_overlay_caps` (overlay.c、C4a)、下の描き直し (layer_head.c の `transition`、C4a) | NOSYS | まだ無い |
| 13 | `int overlay_blit_check(struct layer_head *, const GFX2_VideoOverlaySet *, const struct video_plan *);` 名は案 | V/overlay.c | C4b (描いて写す道を聞く) | `overlay_route` (C4a) | NOSYS (CPU の道へ落ちる) | まだ無い |
| 14 | `int overlay_blit_emit(struct layer_head *, const struct layer_candidate *c, const GXRect *r);` | V/overlay.c (宣言 V/layer_private.h) | C4b (動画の四角を front へ。候補 `c` だけを読む) | `layer_present` (layer_present.c、C4b: 帯の輪の後に 1 回)、`transition` (layer_head.c、C4b: `display` の輪の後と、番地だけの更新) | NOSYS | まだ無い |
| 15 | `int video_snapshot_frames(struct video_read_view *);` | V/video_snapshot.c (宣言 V/video.h) | C4b (`live[]` の平面を写す。`snapshot[]`・`pitch[]`・頁のほかは呼び手が入れる) | `set_video` (overlay.c、C4b)、`transition` (layer_head.c、C4b)、`video_blit` (video_blit.c、C4b) | NOSYS (SET・写しを断る) | まだ無い |
| 16 | `int gfx2_ext_single(struct gfx2_adapter *, const GFX2_ExtHeader *rec, const struct gfx2_ext_ref *ref, u32 nref, const struct gfx2_rect *clip, int check, u32 *how);` | V/extended.c (宣言 V/extended.h) | C5a (単独の記録を `ext` で後端へ。参照は 6 個まで。答えは 1 冊目 §4.1。`clip` も C5a が足す) | `composite_hw` (extended_2d.c の static、C5a)、`video_blit_hw` (video_plan.c、C5a)、能力の問い (video_caps.c・extended.c、C5a)、`overlay_blit_check`・`overlay_blit_emit` (C4b) | `*how = GFX2_HOW_NOSUPPORT` で 0 | まだ無い |
| 17 | `int gfx2_ext_prop(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *);` 名は案 | V/extended.c | C5a | `gfx2_extended_for` (C5a) | NOSYS | まだ無い |
| 18 | `void gfx2_prop_owner_exit(u32 owner);` 名は案 | V/owner_release.c | C5a (装置の値の書き戻し) | `gfx2_ext_owner_exit` (C3b) | 何もしない | まだ無い |
| 19 | `static int gfx2_ext_list_mpeg(struct list_scan *l, GFX2_ExtHeader *rec);` (C5b が、スタブを消して `record` より前に本物を置き、`record` の 6 の枝を `gfx2_ext_list_mpeg(l, p)` に替え、extended.h の宣言を消す。面を結ぶ `bind_surface` が `l` の呼び手の持ち主を使うため) | V/ext_list.c | C5b (長さ・こまは最初の記録で 1 回・dst = W・sid の付け替え) | `gfx2_ext_list_prepare` の中の `record` (C3a、番号が 6 の時) | **INVAL** | まだ無い |
| 20 | `int gfx2_mpeg_macroblocks(GX *, const GFX2_MpegMacroblock *const *, unsigned long n);` 戻り値は負 = 失敗、`GFX2_HOW_SW`・`GFX2_HOW_HW` = 使った道 | U/mpeg_block.c、sdk/include/os32/os32_gfx2_mpeg.h | C5b | gfxdiag_mpeg.h の `mpeg_test` (C5b)、ツリーの外の再生 | NOSYS | まだ無い。**型と一緒に C5b が置く** |
| 126 | `int video_blit_hw(const struct video_request *, const struct video_plan *, int check, u32 *how);` | V/video_plan.c (宣言 V/video.h) | C5a (動画の写し 7 を `gfx2_ext_single` へ) | `plan_blit` (video_plan.c、C5a)、`video_run` (video_ext.c、C5a) | 置かない (呼び手と同じ段) | まだ無い |
| 139 | `void gfx2_probe_surf(const struct gfx2_adapter *, u32 fmt, u32 w, u32 h, struct gfx2_surf *out);` (能力を聞く時の仮の面) | V/extended.c (宣言 V/extended.h) | C5a | COMPOSITE・動画の能力の問い (extended.c・video_caps.c、C5a)、`overlay_blit_check` (C4b)、`gfx2_mpeg_caps` (C5b) | 置かない | まだ無い |
| 140 | `int video_snapshot_check(const struct video_plan *);` (NONE の平面を READBACK で読めるか) | V/video_snapshot.c (宣言 V/video.h) | C4b | `video_snapshot_fill` (video_snapshot.c)、`set_video` (overlay.c)、`plan_blit` (video_plan.c)、全部 C4b | 置かない | まだ無い |

`gfx2_ext_prop` (17) は `gfx2_ext_single` を呼ばない (fence を取らないので、後端の 3 つの口を直に呼ぶ)。

### 1.2 GeForce (64 本)

`struct gf3d_need { u32 words, frags; };` (名は案、GF/gf3d.h) = 積む語の数と固定の fragment の数 (3g §4.3)。`g` = `struct gf_v2 *`、`x` = `const struct gfx2_ext *`、`st` = `const struct gfx2_3d_state *`。宣言は全部 GF/gf3d.h (21 は command.h、65〜69 は gf_mpeg.h、70〜72 は gf_prop.h。ヘッダの名も案)。

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 21 | `int gf2_reserve(struct gf2_chan *, u32 words, u32 dl);` | GF/push.c | G1a | `gf3d_room` (gf3d.h、G1b)、`gf3d_emit` (G1b)、`gf3d_quad_emit` (G9b) | NOSYS | まだ無い |
| 22 | `int gf3d_init(struct gf3_ctx *, struct gf2_chan *, u32 dl);` 引数は案 | GF/gf3d_objects.c (新) | G1b | `gf_v2_start` (gf_v2_life.c、G1b。`gf_v2_gart_start` が 0 の直後) | NOSYS | まだ無い |
| 23 | `int gf3d_check(struct gf_v2 *, const struct gfx2_ext *);` | GF/gf3d_list.c (新) | G1b (なめる骨組み) | `check` の `ext` の枝 (gf_v2_ops.c、G1b) | NOSYS | まだ無い |
| 24 | `int gf3d_emit(struct gf_v2 *, const struct gfx2_ext *);` | GF/gf3d_list.c | G1b (3 回のなめ方) | `emit` の `ext` の枝 (gf_v2_ops.c、G1b) | IO | まだ無い |
| 25 | `void gf3d_caps(const struct gf_v2 *, GFX2_Caps *);` 名は案 | GF/gf3d_list.c | G1b (下の `*_caps` を順に呼ぶ) | `caps` (gf_v2_ops.c、G1b) | 何も書かない | まだ無い |
| 26 | `int gf3d_target_check(g, x, st, struct gf3d_need *);` 名は案 | GF/gf3d_target.c (新) | G2 | `gf3d_check` (G1b、32・39 の前)、`gf3d_quad_check` (G9b) | NOSYS | まだ無い |
| 27 | `int gf3d_target(g, x, st, u32 dl);` 引数は案 (描き先と枠を積む) | GF/gf3d_target.c | G2 | `gf3d_emit` (G1b)、`gf3d_quad_emit` (G9b) | IO | まだ無い |
| 28 | `int gf3d_clear_check(g, x, st, const GFX2_3dClear *, struct gf3d_need *);` 名は案 | GF/gf3d_target.c | G2 | `gf3d_check` (G1b、39) | NOSYS | まだ無い |
| 29 | `int gf3d_clear(g, x, st, const GFX2_3dClear *, u32 dl);` 名は案 | GF/gf3d_target.c | G2 | `gf3d_emit` (G1b、39) | IO | まだ無い |
| 30 | `void gf3d_target_caps(GFX2_Caps *);` 名は案 (`max_rt`) | GF/gf3d_target.c | G2 | `gf3d_caps` (G1b) | 何も書かない | まだ無い |
| 31 | `int gf3d_vertex_check(g, x, st, struct gf3d_need *);` 名は案 | GF/gf3d_draw.c (新) | G3 | `gf3d_check` (G1b、32 の前)、`gf3d_quad_check` (G9b) | NOSYS | まだ無い |
| 32 | `int gf3d_vertex(g, x, st, u32 dl);` 名は案 (VTXFMT・VTXBUF) | GF/gf3d_draw.c | G3 | `gf3d_emit` (G1b)、`gf3d_quad_emit` (G9b) | IO | まだ無い |
| 33 | `int gf3d_vertex_fixed(g, u32 dl);` 名は案 (固定の頂点プログラムを置く) | GF/gf3d_draw.c | G3 | `gf3d_emit` (G1b、頂点が lang 0 の時)、`gf3d_quad_emit` (G9b) | IO | まだ無い |
| 34 | `int gf3d_draw_check(g, x, st, const GFX2_3dDraw *, struct gf3d_need *);` 名は案 | GF/gf3d_draw.c | G3 | `gf3d_check` (G1b、32)、`gf3d_quad_check` (G9b) | NOSYS | まだ無い |
| 35 | `int gf3d_draw(g, x, st, const GFX2_3dDraw *, u32 dl);` 名は案 | GF/gf3d_draw.c | G3 | `gf3d_emit` (G1b、32)、`gf3d_quad_emit` (G9b) | IO | まだ無い |
| 36 | `void gf3d_draw_caps(GFX2_Caps *);` 名は案 (`max_streams`・`max_prim`・`max_index`・`max_inline_words`) | GF/gf3d_draw.c | G3 | `gf3d_caps` (G1b) | 何も書かない | まだ無い |
| 37 | `int gf3d_state_check(g, x, st, struct gf3d_need *);` 名は案 (33・40・41) | GF/gf3d_state.c (新) | G4 | `gf3d_check` (G1b、32・39 の前)、`gf3d_quad_check` (G9b) | NOSYS | まだ無い |
| 38 | `int gf3d_state(g, x, st, u32 dl);` 名は案 | GF/gf3d_state.c | G4 | `gf3d_emit` (G1b)、`gf3d_quad_emit` (G9b) | IO | まだ無い |
| 39 | `int gf3d_texture_check(g, x, st, u32 unit, struct gf3d_need *);` 名は案 | GF/gf3d_texture.c (新) | G5a | `gf3d_check` (G1b、結んである unit ごと)、`gf3d_quad_check` (G9b) | NOSYS | まだ無い |
| 40 | `int gf3d_texture(g, x, st, u32 unit, u32 dl);` 引数は案 | GF/gf3d_texture.c | G5a | `gf3d_emit` (G1b)、`gf3d_quad_emit` (G9b) | IO | まだ無い |
| 41 | `void gf3d_texture_caps(GFX2_Caps *);` 名は案 (`max_tex_w`・`max_tex_h`・`max_aniso`) | GF/gf3d_texture.c | G5a | `gf3d_caps` (G1b) | 何も書かない | まだ無い |
| 42 | `int gf3d_fragment_check(g, x, st, struct gf3d_need *);` 名は案 (lang 0 の組) | GF/gf3d_fragment.c (新) | G5b | `gf3d_check` (G1b、fragment が lang 0 の時) | NOSYS | まだ無い |
| 43 | `int gf3d_fragment_upload(g, x, u32 dl);` 名は案 (`emit` の 1 回目。語を作って `gf3_ifc` で置く) | GF/gf3d_fragment.c | G5b | `gf3d_emit` (G1b) | IO | まだ無い |
| 44 | `int gf3d_fragment(g, x, st, u32 dl);` 名は案 (DRAW の前に 0x08e4 ほかを積む) | GF/gf3d_fragment.c | G5b | `gf3d_emit` (G1b) | IO | まだ無い |
| 45 | `void gf3d_fragment_caps(GFX2_Caps *);` 名は案 (**`tier3d_now` = 1**、lang 0、2 枚) | GF/gf3d_fragment.c | G5b | `gf3d_caps` (G1b) | 何も書かない | まだ無い |
| 46 | `int gf3d_program_check(g, x, st, struct gf3d_need *);` 名は案 (36 の lang 1) | GF/gf3d_program.c (新) | G6 | `gf3d_check` (G1b、32 の所、頂点か fragment が lang 1 の時) | NOSYS | まだ無い |
| 47 | `int gf3d_program(g, x, st, u32 dl);` 名は案 | GF/gf3d_program.c | G6 | `gf3d_emit` (G1b、32 の前、頂点か fragment が lang 1 の時) | IO | まだ無い |
| 48 | `int gf3d_constant_check(g, x, const GFX2_3dConstant *, struct gf3d_need *);` 名は案 | GF/gf3d_program.c | G6 | `gf3d_check` (G1b、37) | NOSYS | まだ無い |
| 49 | `int gf3d_constant(g, x, const GFX2_3dConstant *, u32 dl);` 名は案 | GF/gf3d_program.c | G6 | `gf3d_emit` (G1b、37) | IO | まだ無い |
| 50 | `void gf3d_program_caps(GFX2_Caps *);` 名は案 (`vs_version`・`ps_version`・16 枚・`max_vp_const`) | GF/gf3d_program.c | G6 | `gf3d_caps` (G1b) | 何も書かない | まだ無い |
| 51 | `int gf3d_layout(void *ctx, const struct gfx2_surf *, struct gfx2_surf_layout *);` | GF/gf3d_layout.c (新) | G7a | 口の表の `.layout` (gf_v2_ops.c、G7a) | NOSYS。**表には G7a まで入れない** | まだ無い |
| 52 | `int gf3d_copy_check(g, x, const GFX2_3dCopy *, struct gf3d_need *);` 名は案 | GF/gf3d_copy.c (新) | G7b | `gf3d_check` (G1b、38 の op 1) | NOSYS | まだ無い |
| 53 | `int gf3d_copy(g, x, const GFX2_3dCopy *, u32 dl);` 名は案 | GF/gf3d_copy.c | G7b | `gf3d_emit` (G1b) | IO | まだ無い |
| 54 | `int gf3d_layout_swizzle(const struct gfx2_surf *, struct gfx2_surf_layout *);` 名は案 | GF/gf3d_copy.c | G7b | `gf3d_layout` (G7a、BUFFER と圧縮と `tiling` の後で必ず。NOSYS なら線形)、`gf3d_copy_check`・`gf3d_copy` (G7b) | NOSYS | まだ無い |
| 55 | `void gf3d_copy_caps(GFX2_Caps *);` 名は案 (`max_tex_d`) | GF/gf3d_copy.c | G7b | `gf3d_caps` (G1b) | 何も書かない | まだ無い |
| 56 | `int gf3d_layout_tiled(struct gf_v2 *, const struct gfx2_surf *, struct gfx2_surf_layout *);` 名は案 | GF/gf3d_layout.c | G7c | `gf3d_layout` (G7a、`tiling` = 1 の時) | NOSYS | まだ無い |
| 57 | `int gf3d_query_check(g, x, const GFX2_3dQuery *, struct gf3d_need *);` 名は案 | GF/gf3d_query.c (新) | G8 | `gf3d_check` (G1b、42) | NOSYS | まだ無い |
| 58 | `int gf3d_query(g, x, const GFX2_3dQuery *, u32 dl);` 名は案 | GF/gf3d_query.c | G8 | `gf3d_emit` (G1b、42) | IO | まだ無い |
| 59 | `int gf3d_query_read(g, x, u8 *buf);` 名は案 (結果の束、記録ごとに 12 byte) | GF/gf3d_query.c | G8 | `readback` の `ext` の枝 (gf_v2_ops.c、G1b) | NOSYS | まだ無い |
| 60 | `int gf3d_raster_ext_check(g, x, st, struct gf3d_need *);` 名は案 (多標本の旗・点の sprite・模様) | GF/gf3d_state.c | G8 | `gf3d_check` の `gf3d_walk` (G1b、33 が追加の組を使うか、前に積んだ 33 が使っていた時) | NOSYS | まだ無い |
| 61 | `int gf3d_raster_ext(g, x, st, u32 dl);` 名は案 | GF/gf3d_state.c | G8 | `gf3d_emit` の `gf3d_walk` (G1b、60 と同じ条件) | IO | まだ無い |
| 62 | `void gf3d_query_caps(GFX2_Caps *);` 名は案 (`max_samples`) | GF/gf3d_query.c | G8 | `gf3d_caps` (G1b) | 何も書かない | まだ無い |
| 63 | `int gf3d_quad_check(struct gf_v2 *, const struct gfx2_exec *);` | GF/gf3d_quad.c (新) | G9b | `gf_v2_plan` の頭 (gf_v2_preflight.c、G9b: ALPHA・SRCKEY つきの COPY)、`check` の LINE の枝 (gf_v2_ops.c、G9b: 斜めの線)、`check` の `ext` の枝 (G1b: 2・7・OVERLAY_SET) | NOSYS | まだ無い |
| 64 | `int gf3d_quad_emit(struct gf_v2 *, const struct gfx2_exec *, u32 dl);` 名は案 | GF/gf3d_quad.c | G9b | `emit` (gf_v2_ops.c。`ext` の枝は G1b、op の枝は G9b) | IO | まだ無い |
| 65 | `int gf_mpeg_object_new(struct gf2_chan *, u32 handle, struct gf2_object *out);` 引数は案 | GF/gf_mpeg.c (新) | G10a | `gf_mpeg_init` (G10a) | NOSYS | まだ無い |
| 66 | `int gf_mpeg_init(struct gf3_ctx *, struct gf2_chan *, u32 dl);` 名は案 | GF/gf_mpeg.c | G10a | `gf3d_init` の終わり (G1b。失敗は MPEG 無しで進む) | NOSYS | まだ無い |
| 67 | `void gf_mpeg_irq(struct gf_foundation *);` 名は案 | GF/gf_mpeg.c | G10a | `gf_irq_handler` の道 (irq.c、G10a) | 何もしない | まだ無い |
| 68 | `int gf_mpeg_check(g, x, const GFX2_ExtHeader *first);` (6 の列) | GF/gf_mpeg.c | G10b | `gf3d_check` (G1b、6 の列の最初の 1 つで 1 回。残りは飛ばす) | NOSYS | まだ無い |
| 69 | `int gf_mpeg_emit(g, x, const GFX2_ExtHeader *first, u32 dl);` 名は案 | GF/gf_mpeg.c | G10b | `gf3d_emit` (G1b、同じ) | IO | まだ無い |
| 70 | `int gf_prop_check(struct gf_v2 *, const GFX2_Prop *);` 名は案 | GF/gf_prop.c (新) | G11 | `check` の `ext` の枝 (G1b、9) | NOSYS | まだ無い |
| 71 | `int gf_prop_set(struct gf_v2 *, const GFX2_Prop *);` 名は案 | GF/gf_prop.c | G11 | `emit` の `ext` の枝 (G1b、9) | IO | まだ無い |
| 72 | `int gf_prop_get(struct gf_v2 *, const GFX2_Prop *, i32 v[2]);` (`v[0]` 今の値、`v[1]` 書き戻す値) | GF/gf_prop.c | G11 | `readback` の `ext` の枝 (G1b、9) | NOSYS | まだ無い |
| 127 | `int gf3d_level(g, const struct gfx2_surf *, const GFX2_3dRef *, u32 *off, u32 *pitch, u32 *linear);` | GF/gf3d_layout.c (宣言 gf3d.h) | G7a | `gf3d_target` (G2)、`gf3d_texture` (G5a)、`gf3d_copy` (G7b) と、それぞれの `*_check` | NOSYS (G1b が置く) | まだ無い |
| 128 | `int gf3d_defaults(struct gf_v2 *, u32 dl);` (既定を積む) | GF/gf3d_list.c | G1b | `gf3d_emit` (G1b)、`gf3d_quad_emit` (G9b) | 置かない | まだ無い |
| 129 | `int gf3d_fragment_one(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, u32 dl);` (今の組の固定の fragment を 1 つ置いて結ぶ) | GF/gf3d_fragment.c | G9b | `gf3d_quad_emit` (G9b) | 置かない | まだ無い |
| 130 | `int gf3d_fragment_put(struct gf_v2 *, const u32 *words, u32 n, u32 control, u32 dl);` (決まった語を次の枠に置いて結ぶ) | GF/gf3d_fragment.c | G9b | `gf3d_fragment_one`・`gf3d_quad_emit` (G9b) | 置かない | まだ無い |
| 131 | `int gf_v2_fill_alu(u32 rop);` (塗りの rop → 0〜15、無ければ −1) | GF/gf_v2_preflight.c (宣言 GF/gf_v2.h) | G9b (`masked` の `fill[]` を使う) | `masked` (今の輪を呼び出しに替える)、`gf3d_quad_check` (G9b、斜めの線) | 置かない | まだ無い |
| 132 | `i32 gf5_volt_check_uv(struct gf5 *, u32 uv);` (表に `uv` と等しい行があれば 0、無ければ `GF5_ERANGE`、表が無ければ `GF5_ENODEV`。`voltage_table` と `entry_uv` を使い、レジスタを書かない) | GF/volt.c (宣言 GF/feature5.h) | G11 | `gf_prop_check` (G11、item 5) | 置かない | まだ無い |
| 133 | `u32 gf5_tile_pitch(u32 row_bytes);` | GF/tile.c (宣言 feature5.h) | G7c | `gf3d_layout_tiled` (G7c) | 置かない | まだ無い |
| 134 | `int gf2_fifo_bind_mpeg(struct gf2_chan *, u32 ctx_off);` | GF/fifo.c (宣言 command.h) | G10a | `gf_mpeg_init` (G10a) | 置かない | まだ無い |
| 135 | `u32 gf3d_slot_rd(struct gf_v2 *, u32 id, u32 k);` | GF/gf3d_objects.c | G1b | `gf3d_query`・`gf3d_query_read` (G8) | 置かない | まだ無い |
| 136 | `void gf3d_slot_wr(struct gf_v2 *, u32 id, u32 k, u32 v);` | GF/gf3d_objects.c | G1b | `gf3d_query` (G8) | 置かない | まだ無い |
| 137 | `static inline int gf3d_room(struct gf2_chan *, u32 now, u32 left, u32 dl);` | GF/gf3d.h | G1b | `gf3d_walk` (G1b)、`gf3d_draw` (G3) | 置かない | まだ無い |
| 138 | `static inline u32 gf3d_f32(i32 n, u32 d);` | GF/gf3d.h | G1b | `gf3d_fragment_upload` (G5b)、`gf3d_copy` (G7b)、`gf3d_quad_emit` (G9b) | 置かない | まだ無い |

Gz と G9a は新しい関数が無い (§1.5)。
`gf5_volt_check_uv` は `struct gf5_test_ops` に載せない (表の大きさ 112 byte は生成の契約で固定)。gf_prop.c は同じ部品の中なので `ops->ctx` を渡して直に呼ぶ。

### 1.3 Rage 128 (11 本、全部 名は案)

スタブは R/r128_3d.c・r128_3d_draw.c・r128_3d_tex.c・r128_3d_state.c に、宣言は R/r128_send.h にある (Rage のスタブの段で置いた)。呼び手の `check`・`emit` の殻は R4a-1 が書く。3D が R4a-1・R4c から借りる物: `r128_send_kind()` (送り方。3D は 2 以上)、`r128_card_addr()` (texture の番地)、`r128_engine_use()` (2D ↔ 3D)、`r128_2d_check`・`r128_2d_emit`・`r128_scale_check`・`r128_scale_emit` (38 の COPY)。送りの口は [RAGE128_STUBS](../ppc/RAGE128_STUBS.md)。

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 73 | `int r128_3d_layout(void *ctx, const struct gfx2_surf *, struct gfx2_surf_layout *);` | R/r128_3d.c (新) | R8a (描き先・深度) | 口の表の `.layout` (r128_v2.c、R8a) | NOSYS。表には R8a まで入れない | まだ無い |
| 74 | `int r128_3d_check(void *ctx, const struct gfx2_ext *);` | R/r128_3d.c | R8a | `check` の `ext` の枝 (r128_v2.c、R4a-1 の後) | NOSYS | まだ無い |
| 75 | `int r128_3d_emit(void *ctx, const struct gfx2_ext *);` | R/r128_3d.c | R8a (2D ↔ 3D、描き先、消し) | `emit` の `ext` の枝 (同上) | IO | まだ無い |
| 76 | `int r128_3d_draw_check(x, st, const GFX2_3dDraw *);` | R/r128_3d_draw.c (新) | R8b | `r128_3d_check` (R8a) | NOSYS | まだ無い |
| 77 | `int r128_3d_draw(x, st, const GFX2_3dDraw *);` | R/r128_3d_draw.c | R8b | `r128_3d_emit` (R8a) | IO | まだ無い |
| 78 | `int r128_3d_tex_layout(const struct gfx2_surf *, struct gfx2_surf_layout *);` | R/r128_3d_tex.c (新) | R8c | `r128_3d_layout` (R8a、用途が texture の時) | NOSYS | まだ無い |
| 79 | `int r128_3d_tex_check(x, st, u32 unit);` | R/r128_3d_tex.c | R8c | `r128_3d_check` (R8a、結んである unit ごと) | NOSYS | まだ無い |
| 80 | `int r128_3d_tex(x, st, u32 unit);` | R/r128_3d_tex.c | R8c | `r128_3d_emit` (R8a) | IO | まだ無い |
| 81 | `void r128_3d_caps(GFX2_Caps *);` (3d §5 の能力を全部。`tier3d_now` は `r128_send_kind()` ≥ 2 の時だけ 1) | R/r128_3d_tex.c | R8c | `caps` (r128_v2.c、R8c が行を足す) | 何も書かない | まだ無い |
| 82 | `int r128_3d_state_check(x, st);` | R/r128_3d_state.c (新) | R8d | `r128_3d_check` (R8a、32・39 の前) | NOSYS | まだ無い |
| 83 | `int r128_3d_state(x, st);` | R/r128_3d_state.c | R8d | `r128_3d_emit` (R8a) | IO | まだ無い |

### 1.4 ライブラリ (43 本)

g3d の公開の 20 本の宣言は 3l §7.1・§7.3 のまま (ここでは名だけ)。L/ の中のファイルの名は設計に無い (案)。

| # | 宣言 | 置くファイル | 書く段 | 呼び手 (書く段) | スタブの答え | 今 |
|---|---|---|---|---|---|---|
| 84〜95 | `g3d_open`・`g3d_close`・`g3d_info`・`g3d_state`・`g3d_texture`・`g3d_upload`・`g3d_mipmaps` (装置の道)・`g3d_free`・`g3d_clear`・`g3d_draw_tlv`・`g3d_flush`・`g3d_present` | L/g3d_list.c (案)、sdk/include/os32/os32_g3d.h | L1 | `g3ddemo`・`gfxdiag 3d` (L5)、`g3d_draw` (L2 → `g3d_draw_tlv`) | NOSYS | まだ無い |
| 96〜98 | `g3d_draw`・`g3d_matrix`・`g3d_lights` | L/g3d_tl.c (案) | L2 | `g3ddemo` (L5) | NOSYS | まだ無い |
| 99 | `int g3d_sw_clear(G3D *, unsigned long mask, unsigned long argb, unsigned long depth, unsigned long stencil);` 名は案 | L/g3d_sw.c (案) | L3a | `g3d_clear` (L1、CPU の道) | NOSYS | まだ無い |
| 100 | `int g3d_sw_draw(G3D *, unsigned long prim, const G3D_TLV *v, unsigned long n, const unsigned short *index, unsigned long ni);` 名は案 | L/g3d_sw.c | L3a | `g3d_draw_tlv` (L1、CPU の道) | NOSYS | まだ無い |
| 101 | `int g3d_sw_texture(G3D *, unsigned long unit);` 名は案 (影の 35 から採り方を決める) | L/g3d_sw_tex.c (案) | L3b | `g3d_sw_draw` (L3a、texture が結んである時だけ) | NOSYS | まだ無い |
| 102 | `int g3d_sw_mipmaps(G3D *, unsigned long id);` 名は案 | L/g3d_sw_tex.c | L3b | `g3d_mipmaps` (L1、CPU の道) | NOSYS | まだ無い |
| 103 | `int g3d_sw_combine(G3D *);` 名は案 (env・霧・鍵・混ぜ・模様の準備) | L/g3d_sw_env.c (案) | L3c | `g3d_sw_draw` (L3a、その状態が既定でない時だけ) | NOSYS | まだ無い |
| 104 | `int g3d_asm(unsigned long stage, const char *text, GFX2_3dProgram *head, unsigned long *code, unsigned long max_words, G3D_AsmConst *consts, unsigned long *nconst);` | L/g3d_asm.c (案) | L4a (段で振り分けるだけ) | `g3ddemo -p` (L5) | NOSYS | まだ無い |
| 105 | `int g3d_asm_vp(const char *text, GFX2_3dProgram *head, unsigned long *code, unsigned long max_words);` 名は案 | L/g3d_asm.c | L4a | `g3d_asm` (L4a) | NOSYS | まだ無い |
| 106 | `int g3d_asm_fp(const char *text, GFX2_3dProgram *head, unsigned long *code, unsigned long max_words, G3D_AsmConst *consts, unsigned long *nconst);` 名は案 | L/g3d_asm_fp.c (案) | L4b | `g3d_asm` (L4a) | NOSYS | まだ無い |
| 107 | `int g3d_fp_constant(G3D *d, unsigned long id, const char *name, const float v[4]);` 戻りと引数の型は案 | L/g3d_asm_fp.c | L4b | `g3ddemo -p` (L5) | NOSYS | まだ無い |
| 108 | `int gfx2_draw_head(GX *g, unsigned long head, unsigned long conn_mask, unsigned long mode, GXSurface **screen);` (2 つ目の画面と、端子ごとの切り替え) | U/ の新しい 1 本、os32_gfx2_draw.h | L6 | `gfxmodes` (L6) | NOSYS | まだ無い |
| 109 | `int gfx2_draw_flip(GX *g, GXSurface *next);` 名は案 | 同上 | L6 | `g3d_present`・`g3d_close` (L1、`G3D_Host` の `flip` を通して) | NOSYS | まだ無い |
| 110 | `int gfx2_draw_vblank(GX *g, unsigned long head);` 名は案 | 同上 | L6 | `gfxmodes` (L6) | NOSYS | まだ無い |
| 111 | `int gfx2_draw_gamma(GX *g, unsigned long head, const unsigned short *rgb768);` 名は案 | 同上 | L6 | `gfxmodes` (L6) | NOSYS | まだ無い |
| 112 | `int gfx2_draw_dpms(GX *g, unsigned long head, unsigned long state);` 名は案 | 同上 | L6 | `gfxmodes` (L6) | NOSYS | まだ無い |
| 113 | `int gfx2_draw_ident(GX *g, GXSurface *s, unsigned long *a, unsigned long *ag, unsigned long *sid, unsigned long *sgen);` | U/surface.c、os32_gfx2_draw.h | L1 | sdk/g3d/stub.c の `host` → `g3d_e_open` (L1) | スタブなし (L1 が本体) | まだ無い |
| 114 | `int g3d_e_open(const G3D_Host *host, GX *g, int w, int h, unsigned long want, G3D **out);` と `int g3d_e_init(KernelAPI *api);` | L/g3d_list.c・g3d_table.c | L1 | sdk/g3d/stub.c (L1) | スタブなし | まだ無い |
| 115 | `void g3d_sw_upload(G3D *, struct g3d_obj *, unsigned long level, const void *pixels, unsigned long pitch);` | L/g3d_sw_tex.c | L3b | `g3d_upload` (L1、CPU の道) | 何もしない | まだ無い |
| 116 | `int g3d_sw_lod(G3D *, unsigned long unit, const G3D_TLV *a, const G3D_TLV *b, const G3D_TLV *c);` (戻りは 1/256 段) | L/g3d_sw_tex.c | L3b | `g3d_sw_draw` (L3a、三角形ごと・texture のある unit だけ) | 0 | まだ無い |
| 117 | `void g3d_sw_tex_span(G3D *, unsigned long unit, const struct g3d_span *, unsigned long *out);` | L/g3d_sw_tex.c | L3b | `g3d_sw_draw` (L3a、`need` の bit 0・1) | 何もしない (101 が先に NOSYS を返すので呼ばれない) | まだ無い |
| 118 | `void g3d_sw_combine_span(G3D *, const struct g3d_span *);` | L/g3d_sw_env.c | L3c | `g3d_sw_draw` (L3a、`need` の bit 2) | 何もしない (103 が先に NOSYS) | まだ無い |
| 119 | `void g3d_sw_blend_span(G3D *, const struct g3d_span *);` | L/g3d_sw_env.c | L3c | `g3d_sw_draw` (L3a、`need` の bit 3) | 何もしない (同上) | まだ無い |
| 120 | `int g3d_asm_parse(const char *text, unsigned long stage, int (*emit)(void *ctx, const struct g3d_asm_insn *), void *ctx, unsigned long *line);` | L/g3d_asm.c、L/g3d_int.h | L4a | `g3d_asm_vp` (L4a)、`g3d_asm_fp` (L4b) | スタブなし (L4a が本体。L4b は L4a の後) | まだ無い |
| 121 | `int gfx2_draw_copy_sid(GXSurface *d, GXRect dr, unsigned long sid, GXRect sr);` | U/transfer.c、os32_gfx2_draw.h | L5g | `os32gui_surface_copy_sid` (L5g) | NOSYS | まだ無い |
| 122 | `int os32gui_surface_copy_sid(u32 surface, int x, int y, unsigned long sid);` | libos32gui の shlib.rs (口 125)、sdk/gui/stub.c、os32_gui_client.h | L5g | `g3ddemo` (L5、窓) | NOSYS | まだ無い |
| 123 | `g3d_frame` (宣言は 3l §7.1) | L/g3d_list.c | L1 | `g3d_present`・`g3d_read` (L1)、`g3ddemo` の窓 (L5) | NOSYS | まだ無い |
| 124 | `g3d_read` (同) | L/g3d_list.c | L1 | `gfxdiag 3d` (L5) | NOSYS | まだ無い |
| 125 | `g3d_program` (同) | L/g3d_list.c | L1 | `g3ddemo -p` (L5) | NOSYS | まだ無い |

L5 は新しい関数が無い (`g3ddemo` の `main` と、gfxdiag.c の中の static)。

### 1.5 中身を足す既存の関数 (スタブは置かない)

| 関数 | ファイル | 足す段と中身 |
|---|---|---|
| `gfx2_extended_for` | V/extended.c | C3b: 43 を `gfx2_ext_list` へ、単独の 32〜42 は INVAL、43 だけ長さの一致を外す。C5a: 9 を `gfx2_ext_prop` へ。C5b: 単独の 6 は INVAL |
| `gfx2_ext_caps_for` | V/extended.c | C3b: 43・`GFX2_3D_CAP`、8 と 32〜42 は INVAL。C5a: 2 は仮の面で `gfx2_ext_single` に聞く。C5b: 6 は仮の束で `be->check` に聞く、`now_sw = exact = 1` |
| `command_bytes` | V/extended.c | C5b: 6 の行を消す |
| `gfx2_reserved_caps` | V/reserved_caps.c | C3b で消す (fixture の `__wrap_gfx2_reserved_caps` も) |
| `gfx2_owner_release` | V/owner_release.c | C3b: 頭で `gfx2_ext_owner_exit` |
| `gfx2_overlay_command`・`gfx2_overlay_caps`・`overlay_drop` | V/overlay.c | C4a: `overlay_route` を通す、借りた面を返す |
| `layer_set` (`transition`) | V/layer_head.c | C4a: 番地だけの更新。C4b: SW に落ちる時の写し、`blit` の候補は `prepare`・`display` を通さず `overlay_blit_emit` |
| `video_plan` (`plan_blit`・`video_plan_input`) | V/video_plan.c | C4a: 鍵・借りた面。C5a: `video_blit_hw` で聞く。C4b: `plan_blit` は、`video_snapshot_check` が 0 なら NOSUPPORT を SW に戻す |
| `video_run` | V/video_ext.c | C5a: HW なら `video_blit_hw` で出す |
| `video_blit` | V/video_blit.c | C4b: NONE の平面がある時は `video_snapshot_frames`、全部の戻りで `video_drop_snapshot` |
| `layer_rows_hit`・`compose`・`layer_present` | V/layer_present.c | C4b: `hit` が `blit` の箱を HW の動画の箱に数えない、帯の輪の後に `overlay_blit_emit` |
| `overlay_route` | V/overlay.c | C4b: `overlay_blit_check` が 0 なら `*how` = HW、`*blit` = 1。SW のカーソルとの重なりの判定は `set_video` へ |
| `gfx2_plan_ext`・`gfx2_ext_2d` | V/extended_2d.c | C5a: COMPOSITE を `composite_hw` で聞き、HW なら `gfx2_run_sync` を通さず `composite_hw` で出す |
| `gfx2_video_caps` (`add_caps`) | V/video_caps.c | C5a: 細かい code ごとに仮の面で聞く |
| `layer_head_adopt` | V/layer_head.c | Gz: `a->v1->cursor_show` を `a->be->cursor_show` に |
| `gfx2_cpu_begin` | V/fence.c | G7a: RAW の面は NOSYS (済み) |
| `gfx2_surf_layout` | V/surface.c | R8c: 今までの形で用途 TEXTURE (SCANOUT でない) の VRAM・GART の面は、先に `be->layout`。NOSYS なら今の線形の式 |
| `gf3d_layout` | GF/gf3d_layout.c | R8c: 今までの形は NOSYS (頭の 1 行) |
| `cursor_layer_image` | V/cursor_layer.c | 同じ段: NOSYS を IO に変えずに返す |
| `gfx2_video_create` | U/video_frame.c | C5b: 引数 `pool` |
| `gfx2_mpeg_block` | U/mpeg_block.c | C5b で消す |
| `describe`・`mpeg_shape`・`restore`・`execute`・`mpeg_iq` | U/mpeg_block.c ほか | C5b: `struct mpeg_shape`・`Block` を消し、検査を `mpeg_picture` (新、絵に 1 回) と `mpeg_shape` (記録に 1 回) に分ける。`describe` と lock は呼び出しに 1 回、`restore` は成分の `plan` と block の番号で書く、SYSMEM の条件を外す (3d §6) |
| `gf2_emit`・`gf2_push_reference`・`gf2_start` | GF/push.c・command.c | G1a: 予約の残りの中では空き待ちも故障の検査もしない。fence と始めで `rsvd` = 0 |
| `gf_v2_start` | GF/gf_v2_life.c | G1b: `gf_v2_gart_start` の直後に `gf3d_init` (`gf3_init` は変えず、印だけ消す) |
| `check`・`emit`・`readback`・`caps` (static、口の表) | GF/gf_v2_ops.c | G1b: `ext` の枝と `gf3d_caps`。G7a: `.layout`。G9a: STRETCH と倍率、GART → GART の M2MF。G9b: `emit` の op の枝、斜めの線、ROP4 の 0xaacc を 3 つの命令に開く |
| `gf_v2_alloc`・`gf_v2_release` | GF/gf_v2_alloc.c | G7c: tile の枠を取る・返す |
| `gf_v2_plan` (`check_shape`)・`gf_v2_scale_geom` | GF/gf_v2_preflight.c | G9a: STRETCH を `gf3_scale_check` へ。G9b: `gf3d_quad_check` |
| `gf3_scale_check`・`gf3_scale_emit` | GF/accel_scale.c | G9a: YUV・1024 角・12.4。G7b: 引数 `bool` → `u32 filter` (0・1・2)、`dst->swz`、多標本、0x0198 を毎回、0x02fc |
| `drain`・`unused_drain` (static) | GF/irq.c | G10a: `drain` の中で `gf_mpeg_irq`。0x00b100 は attach の時だけ掃く |
| `geforce_backend_feature5_bind` | GF/backend_geforce.c | G7c: `gf_v2_inst.g5 = g` |
| `gf_start`・`gf_display_palette`・`gf_display_blank` | GF/service.c、GF/display/palette.c・blank.c | Gz: `display4` の枝だけ残す |
| `gfx2_draw_mode_pick` | U/modekey.c | L6: 端子の欄 (`GFX2_ModeWant` の `head`・`conn`) |
| `gfx2_draw_mode`・`gfx2_draw_close`・`gfx2_draw_create` | U/context.c・surface.c | L6: `mode_apply` を切り出す、閉じる時の戻し、`GX_USAGE_SCANOUT` |
| `reserved_3d`・`main` | userland/system/gfxdiag.c | L5: `3d` と `dev` |
