# 3D・動画・装置の値の記録と、各装置への訳 (2 冊目)

> 状態: **確定 (2026-12-27)**。1 冊目は [GFX3D_DESIGN.md](GFX3D_DESIGN.md) (HAL の形・土台の直し・段の表・受入)。
この冊は、公開のヘッダの全文、記録の意味、GeForce 6200 (以下 GF) と Rage 128 Pro (以下 Rage) への訳、ライブラリの範囲を決める。**動かして確かめた物は無い。**
略号: M = Mesa nv30 (MIT)、XN = xf86-video-nouveau/src (MIT)、XML = envytools の nv30-40_3d.xml、NM = Mesa nouveau_video.c と nvkm の mpeg/nv44.c・nv40.c (MIT)、HW2 = Rage 128 の手順のまとめ、V = sys/hal/gfx/v2、GF/ = sys/dev/video/geforce、R/ = sys/dev/video/rage128。

## 1. 公開のヘッダ (段 C1 がこのまま置く)

### 1.1 sdk/include/os32/os32_gfx2_3d.h (新、C89)

```c
#include "os32_gfx2.h"
#include "os32_gfx2_video.h"
typedef unsigned long GFX2_F32;            /* IEEE754 単精度の bit 列。カーネルは中を計算しない */

/* 面 */
#define GFX2_SHAPE_2D 0
#define GFX2_SHAPE_CUBE 1                  /* w = h。面の順は +X -X +Y -Y +Z -Z */
#define GFX2_SHAPE_VOLUME 2
#define GFX2_SHAPE_BUFFER 3                /* 頂点・index・プログラム。bytes だけを使い、w・h・d・fmt は 0 */
#define GFX2_FMT_Z16 0x40
#define GFX2_FMT_Z24S8 0x41                /* 語は 深度<<8 | stencil */
#define GFX2_FMT_ARGB4444 0x42
#define GFX2_FMT_AL88 0x43                 /* 語は A<<8 | L */
#define GFX2_FMT_DXT1 0x44
#define GFX2_FMT_DXT3 0x45
#define GFX2_FMT_DXT5 0x46
#define GFX2_FMT_RGBA16F 0x47
#define GFX2_FMT_RGBA32F 0x48
#define GFX2_FMT_R32F 0x49
#define GFX2_FMT_GR16 0x4a
#define GFX2_USE_TARGET 0x20               /* 3D の描き先 (色・深度) */
#define GFX2_USE_BUFFER 0x40
typedef struct { unsigned short w, h, d;   /* VOLUME 以外は d = 1 */
    unsigned char fmt, pool, usage, shape, levels, samples /* 1・2・4 */, tiling, zero[3];
    unsigned long bytes; } GFX2_SurfaceSpec;                                          /* 20 B */
typedef struct { unsigned long off, pitch, slice_bytes; } GFX2_SurfaceLevel;          /* 圧縮の形式の pitch は 4 行ぶん */
typedef struct { unsigned long bytes, face_bytes, levels, flags;
    GFX2_SurfaceLevel level[13]; } GFX2_SurfaceLayout;                                /* 172 B。face_bytes は CUBE だけ */
#define GFX2_LAYOUT_RAW 1                  /* 並びが装置の物。lock・2D の命令・走査は NOSYS、出し入れは 38 の COPY */
int gfx2_surface_create_ex(unsigned long a, const GFX2_SurfaceSpec *spec, unsigned long *sid, GFX2_SurfaceLayout *layout);
#define GFX2_3D_CAP(use, fmt) (0x20000ul | (unsigned long)(use) << 8 | (fmt))         /* gfx2_ext_caps の code。use は用途の bit そのもの */

/* 拡張の番号 (32〜42 は os32_gfx2.h) */
#define GFX2_EXT_PROP 9u
#define GFX2_EXT_LIST 43u
#define GFX2_LIST_MAX 65536ul              /* 頭を含む全体の byte */
#define GFX2_LIST_SURFACES 128             /* 1 束が指す別々の面の数 */

/* 比べ・stencil・混ぜ・図形の値 */
#define GFX2_CMP_NEVER 0                   /* 1 <  2 =  3 <=  4 >  5 !=  6 >=  7 always */
#define GFX2_CMP_LESS 1
#define GFX2_CMP_EQUAL 2
#define GFX2_CMP_LEQUAL 3
#define GFX2_CMP_GREATER 4
#define GFX2_CMP_NOTEQUAL 5
#define GFX2_CMP_GEQUAL 6
#define GFX2_CMP_ALWAYS 7
#define GFX2_STENCIL_KEEP 0                /* 1 zero 2 replace 3 +1(止める) 4 -1(止める) 5 反転 6 +1(回る) 7 -1(回る) */
#define GFX2_BLEND_ZERO 0                  /* 1 one、2/3 元の色/1-、4/5 元のα/1-、6/7 先のα/1-、8/9 先の色/1-、10 飽和、11/12 一定の色/1-、13/14 一定のα/1- */
#define GFX2_EQ_ADD 0                      /* 1 min 2 max 3 元-先 4 先-元 */
#define GFX2_PRIM_POINTS 1                 /* 2 線 3 輪 4 折れ線 5 三角形 6 帯 7 扇 8 四角 9 四角の帯 10 多角形 */
#define GFX2_PRIM_LINES 2
#define GFX2_PRIM_LINE_STRIP 4
#define GFX2_PRIM_TRIANGLES 5
#define GFX2_PRIM_TRISTRIP 6
#define GFX2_PRIM_TRIFAN 7
#define GFX2_WRAP_REPEAT 0                 /* 1 鏡 2 端で止める 3 縁の色 4 clamp 5 鏡+端 6 鏡+縁 7 鏡+clamp */
#define GFX2_ENV_MODULATE 0                /* 1 置き換え 2 decal 3 混ぜる 4 足す (§3) */

/* 記録。欄は全部 32 bit。**全部 0 の記録 = 既定の状態** (32・34・36 lang 1・37・38・39・42 を除く) */
typedef struct { GFX2_ExtHeader h; unsigned long check; } GFX2_ExtList;               /* 43。後ろに記録を並べる。h.bytes は全体 */
typedef struct { unsigned long sid, level, face, slice; } GFX2_3dRef;
typedef struct { GFX2_ExtHeader h; unsigned long prim, first, count,
    index_sid, index_off, index_bits /* 0 = index 無し、16、32 */, restart /* 1 = 使う */, restart_index; } GFX2_3dDraw;          /* 32 */
typedef struct { GFX2_ExtHeader h; unsigned long flags;
    long vx, vy; unsigned long vw, vh;     /* viewport。vw = 0 なら描き先の全体 */
    GFX2_F32 scale[4], translate[4], znear, zfar;   /* lang 1 の頂点だけ。scale[0] = 0 なら恒等 (倍率 1・移動 0・深度 0〜1) */
    long sx, sy; unsigned long sw, sh;     /* flags の SCISSOR の時だけ */
    unsigned long cull /* 0 無し 1 表 2 裏 3 両方 */, fill_front, fill_back /* 0 塗り 1 線 2 点 */;
    unsigned long clip_planes /* bit 0-5 */, sample_off /* 描かないサンプルの bit */;
    GFX2_F32 offset_factor, offset_units;  /* units の 1 は深度の最小の段の半分 */
    GFX2_F32 point_size;                   /* 0 = 1.0 */
    unsigned long line_width;              /* 1/8 画素。0 = 8 */
    unsigned long sprite;                  /* 点の sprite で置き換える texture 座標の bit 0-7。0 = 切 */
    unsigned long fog_color;               /* 0xRRGGBB。固定の fragment だけ */
    unsigned long stipple[32]; } GFX2_3dRaster;                                                                                  /* 33 */
#define GFX2_RS_FLAT 0x1u
#define GFX2_RS_FRONT_CCW 0x2u             /* 画面 (y は下向き) で反時計回りが表。無ければ時計回りが表 */
#define GFX2_RS_SCISSOR 0x4u
#define GFX2_RS_FOG 0x8u                   /* 固定の fragment の霧 */
#define GFX2_RS_SPECULAR 0x10u             /* 固定の fragment で鏡面を足す */
#define GFX2_RS_STIPPLE 0x20u
#define GFX2_RS_OFFSET_FILL 0x40u
#define GFX2_RS_OFFSET_LINE 0x80u
#define GFX2_RS_OFFSET_POINT 0x100u
#define GFX2_RS_LINE_SMOOTH 0x200u
#define GFX2_RS_POLY_SMOOTH 0x400u
#define GFX2_RS_TWO_SIDE 0x800u            /* 裏の色を使う (lang 1) */
#define GFX2_RS_DEPTH_CLAMP 0x1000u
#define GFX2_RS_MULTISAMPLE 0x2000u
#define GFX2_RS_ALPHA_COVERAGE 0x4000u
#define GFX2_RS_ALPHA_ONE 0x8000u
typedef struct { unsigned long slot, sid, offset, stride, type, count; } GFX2_3dAttr;                                            /* 24 B */
#define GFX2_ATTR_BGRA8 0                  /* 語 0xAARRGGBB */
#define GFX2_ATTR_S16N 1                   /* 2 F32  3 F16  4 U8 正規化  5 S16  7 U8 (6 は無い) */
#define GFX2_ATTR_F32 2
typedef struct { GFX2_ExtHeader h; unsigned long n, inline_words;
    GFX2_3dAttr a[1]; /* n 個、その後ろに inline_words 語 */ } GFX2_3dVertex;                                                    /* 34 */
typedef struct { GFX2_ExtHeader h; unsigned long unit, sid /* 0 = 外す */, wrap_s, wrap_t, wrap_r,
    min, mag /* 0 最近傍 1 双線形 */, mip /* 0 無し 1 最近傍 2 線形 */, aniso /* 0・1 = 切、2 4 6 8 10 12 16 */,
    border /* 0xAARRGGBB */, cmp, flags, key /* 0xRRGGBB */, env, env_color /* 0xAARRGGBB */;
    long lod_bias; unsigned long lod_min, lod_max; /* 1/256 段。lod_max = 0 は上限なし */ } GFX2_3dTexture;                      /* 35 */
#define GFX2_TX_UNNORMALIZED 1u            /* 座標が texel (2D、mip なし、端で止める系だけ) */
#define GFX2_TX_KEY 2u                     /* 固定の fragment の段 0 だけ。min = mag = mip = 0 だけ */
#define GFX2_TX_SRGB 4u                    /* 読む時に線形へ */
#define GFX2_TX_COMPARE 8u                 /* 深度の texture を r と cmp で比べる */
typedef struct { GFX2_ExtHeader h; unsigned long stage /* 0 fragment 1 頂点 */, lang /* 0 固定 1 NV40 の語 */,
    sid, offset, words, in_mask, out_mask, control;
    unsigned long code[1]; /* 頂点の lang 1 だけ words 語 */ } GFX2_3dProgram;                                                    /* 36 */
typedef struct { GFX2_ExtHeader h; unsigned long first, count; GFX2_F32 v[4]; /* count 組 */ } GFX2_3dConstant;                   /* 37。頂点の段だけ */
typedef struct { GFX2_ExtHeader h; unsigned long op /* 0 */, ncolor; GFX2_3dRef color[4], depth; } GFX2_3dTarget;                 /* 38 */
typedef struct { GFX2_ExtHeader h; unsigned long op /* 1 */, filter /* 0 最近傍 1 双線形 */; GFX2_3dRef src, dst;
    long sx, sy; unsigned long sw, sh; long dx, dy; unsigned long dw, dh; } GFX2_3dCopy;                                         /* 38 */
typedef struct { GFX2_ExtHeader h; unsigned long mask, color /* 0xAARRGGBB */, depth /* 生の整数 */, stencil; } GFX2_3dClear;     /* 39 */
#define GFX2_CLEAR_DEPTH 1u                /* 2 stencil、0x10 R 0x20 G 0x40 B 0x80 A */
typedef struct { unsigned long func, ref, mask, wmask, fail, zfail, zpass; } GFX2_3dStencil;
typedef struct { GFX2_ExtHeader h; unsigned long flags, zfunc; GFX2_3dStencil front, back;
    GFX2_F32 bounds_min, bounds_max; } GFX2_3dDepthStencil;                                                                      /* 40 */
#define GFX2_DS_TEST 1u                    /* 2 深度を書く 4 stencil 8 裏は別の組 16 深度の範囲 */
typedef struct { GFX2_ExtHeader h; unsigned long flags, afunc, aref /* 0〜255 */, src_rgb, dst_rgb, src_a, dst_a, eq_rgb, eq_a,
    color /* 0xAARRGGBB */, logic /* 0〜15、GL の順 */, mask_off; } GFX2_3dBlend;                                                 /* 41 */
#define GFX2_BL_ALPHA_TEST 1u              /* 2 混ぜる 4 logic op 8 dither、bit 8+i = 描き先 i では混ぜない */
typedef struct { GFX2_ExtHeader h; unsigned long op, id /* 0〜31 */, wait, out; } GFX2_3dQuery;                                  /* 42 */
#define GFX2_Q_BEGIN 0                     /* 1 終わり 2 結果 3 時刻を取る 4 id の数が 0 の間は描かない 5 条件を外す */
typedef struct { unsigned long ready, lo, hi; } GFX2_3dResult;     /* 隠れの数は lo。時刻は hi:lo ns */
typedef struct { GFX2_ExtHeader h; unsigned long head, item, set, value, out; } GFX2_Prop;                                       /* 9 */
```

- 大きさの照合は、今の `gfx2_chk_*` と同じ型の typedef を各構造体に 1 行置く (ILP32 の時だけ)。Rust の側 (sdk/rust/os32api/src/gfx2_3d.rs、新) に同じ定義を置く。
- 並びの理由: 比べ・logic op・prim は NV40 の番号から定数を引いた物、stencil 0〜5・混ぜの係数 0〜10・wrap 0〜3 は Rage の番号そのまま。訳の表が最少になる。
- **面の中の番地** (RAW でない面、全装置で同じ読み方): `face × face_bytes + level[l].off + slice × level[l].slice_bytes + y × level[l].pitch`。`off` は 1 面の中の位置で、`face_bytes` は CUBE 以外 0。段 l の大きさは `max(w >> l, 1)` × `max(h >> l, 1)`、VOLUME の枚は `max(d >> l, 1)`。圧縮の形式の y は block の行 (4 画素)。
- BUFFER の答えは全装置で `levels = 1`・`level[0] = {0, bytes, bytes}`。lock の pitch も bytes。装置の境界の揃えは `align` と `bytes` の切り上げで表す。
- SYSMEM の面の並びは装置に依らず中核の式 (1 冊目 §4.2)。COPY の相手にならず、装置の `layout` は SYSMEM を受けない。段ごとの pitch は必ず `level[]` から読む (装置の線形は全段で同じ pitch、SYSMEM は段ごと)。

### 1.2 ほかの公開の型 (同じ段 C1)

| ヘッダ | 変え方 |
|---|---|
| os32_gfx2.h `GFX2_Caps` | `reserved[4]` を `max_tex_d, max_aniso, max_vp_const, max_samples` に。末尾に `max_inline_words, y_bias_256` を足す (256 → 264 B)。`GFX2_EXT_LIST`・`PROP` と照合の typedef も |
| os32_gfx2_video.h `GFX2_VideoOverlaySet` | 末尾に `unsigned long key_mode /* 0 無し 1 先の鍵 */, key;` (88 → 96 B) |
| os32_gfx2_mpeg.h `GFX2_MpegBlock` (この行だけ段 C5b) | `GFX2_MpegMacroblock` に替える (§6)。`gfx2_mpeg_block` は `gfx2_mpeg_macroblock` に |

## 2. 記録の意味と検査

### 2.1 束 (43)
- 32〜42 と 6 は**束の中だけ**。単独で渡すと INVAL。束の中に 43・9・ほかの番号があれば INVAL。
- 各記録: `h.bytes` は 4 の倍数で、その番号の最小の長さ以上、残り以下。可変なのは 34・36・37・6 だけで、欄から計算した長さと一致。ほかは型の大きさと一致。
- 束の頭で状態は既定に戻る。前の束の状態は残らない。**既定の束は「描き先なし」なので、38 の op 0 の前の 32・39 は INVAL。**
- 後の記録が前の同じ番号 (35 は unit ごと、36 は stage ごと、37 は番地ごと) を置き換える。
- `check` = 1 は積まずに、HOW_HW か HOW_NOSUPPORT を返す。
- 戻り値: 0 / INVAL (形・範囲・面) / NOSYS (この装置・この組み合わせ・この CPU でできない) / STALE / BUSY (lock 中の面) / NOSPC / IO (LOST)。**0 と IO 以外は、何も積んでいない。** 束の途中まで実行して断る事は無い。
- 完了: 束に fence 1 つ。番号が要る時は `gfx2_submit` を n = 0 で呼び、`fence` を読む (今の作りのまま)。
- 可変長の記録の長さ: 34 = `offsetof(a) + 24 × n + 4 × inline_words`、36 = `offsetof(code) + (stage = 1 かつ lang = 1 なら 4 × words、ほかは 0)`、37 = `offsetof(v) + 16 × count`。
- 使わない sid の欄は 0 (違えば INVAL): `ncolor` より後ろの `color[]`、`index_bits` = 0 の `index_sid`、lang 0 の 36 の `sid`。lang 0 の 36 はほかの欄を見ない。`sid` = 0 の 35 は unit だけを見る。
- 中核が INVAL で見るのは §2.2・§2.3 に書いた物だけ。ヘッダの注記の条件 (UNNORMALIZED・KEY が使える形など) は後端が NOSYS で答える。

### 2.2 各記録の検査 (「中核」= INVAL を出す。「後端」= NOSYS を出す。両機種の違いは §4・§5)

| 番号 | 中核が見る事 |
|---|---|
| 32 DRAW | 描き先があり、34 があり、prim 1〜10、count > 0。index 無し: 最大の番号 = first + count − 1。index あり: 面は SYSMEM か GART、同じ束で書かれていない、index_off + count × 幅 ≤ bytes。`first` は 0。中核が全部読み (restart の番号は除く) 最大の番号を出す。属性ごとに 64 bit で `offset + 最大の番号 × stride + 型の幅 × count ≤ 面の bytes`。頂点の数 ≤ `caps.max_prim` |
| 33 RASTER | 列挙の範囲、旗の未知の bit。viewport と scissor の値は見ない。描く範囲は使う時に `gfx2_3d_rect` (1 冊目 §3.3) で出す。負の始点・はみ出しは断らず、空になった 32・39 は何も描かずに 0 を返す |
| 34 VERTEX | n 1〜16、slot は昇順で重複なし、stride ≤ 255、count 1〜4 (BGRA8 は 4)、面は用途 BUFFER・置き場 VRAM か GART。sid = 0 は次の 2 つだけ: (a) 固定の頂点の並び (§3) で全部の属性が sid 0 → 埋めた頂点。inline_words = stride/4 × 頂点の数、≤ `caps.max_inline_words` (b) lang 1 で stride 0・F32 × 4 → 埋めた 4 語が定数の属性。sid ≠ 0 で stride 0 は INVAL |
| 35 TEXTURE | unit < `caps.max_tex_stages`、面は用途 TEXTURE。COMPARE は深度の形式だけ。段の範囲は面の levels で切る。段 1 は段 0 がある時だけ (固定の fragment の時)。35 で結んだ面が今の描き先と同じ面なら INVAL |
| 36 PROGRAM | lang 1 は `caps.vs_version`・`ps_version` が 1 の時だけ (無ければ NOSYS)。頂点: sid 0、words は 4 の倍数で 4〜2048。fragment: 面は用途 BUFFER・VRAM か GART、offset は 64 の倍数、words は 4 の倍数で 4〜16384 語・面の中。**命令の中身は見ない** |
| 37 CONSTANT | count ≥ 1、first + count ≤ `caps.max_vp_const` |
| 38 TARGET | ncolor ≤ `caps.max_rt`、色か深度の少なくとも 1 つ、面は用途 TARGET、段・面・枚が範囲の中、全部の描き先の幅・高さ・サンプル数・tiling・RAW の有無が同じ、色が 2 枚以上なら形式も同じ。**色が 16 bpp なら深度は Z16、32 bpp なら Z24S8、ほかの幅の色に深度は付けられない** |
| 38 COPY | §2.3 |
| 39 CLEAR | mask が描き先に有る物だけ。浮動小数点の色は NOSYS (四角を描いて消す)。scissor が効く |
| 40・41 | 列挙の範囲、aref・ref・mask ≤ 255 |
| 42 QUERY | id の持ち主が呼び手 (§2.4)。op 2 は、束の中が op 2 だけの時に限る。`out` は書ける番地で 12 B |

- 面の共通の検査: 持ち主、世代、`state` が IDLE (lock 中は BUSY)、LOST でない、走査中の別名でない。
- **語の並び**: 記録の中の語 (埋めた頂点・色・定数・プログラム) は CPU の並び。面の中の語は LE。後端は記録の語を LE にして送り、面の中の語を CPU で送る時は LE として読んでから送る。装置が DMA で読む面には手を触れない。

- 32: index の面は用途 BUFFER。`index_bits` は 0・16・32、`index_off` は幅の倍数、`restart` は 0・1、`first + count` は 64 bit で持つ。型の幅 (type 0〜7) は 1・2・4・2・1・2・無し・1 byte。埋めた頂点は `inline_words` が `stride / 4` の倍数で、32 の所で `(最大の番号 + 1) × stride / 4 ≤ inline_words`。
- 32 の所で確かめる関係 (INVAL): 頂点の段が lang 0 なら 34 が §3 の表と一致 (n は 4 で stride 32、5 で 40。`tex[1]` があれば 40。面の時は全部同じ sid で、offset は先頭 + 表の byte)。stride 0 の定数の属性は頂点の段が lang 1 の時だけ。結んだ texture が今の描き先の面でない。固定の fragment で段 1 があれば段 0 もある。
- 38 TARGET: 色は深度でない形式、深度は Z16・Z24S8。段 < levels、面 < 6 (CUBE。ほかは 0)、枚 < `max(d >> 段, 1)` (VOLUME。ほかは 0)。大きさは `gfx2_3d_ref_size` で比べる。色の幅は surface.c の表を `u32 gfx2_fmt_bytes(u32 fmt)` として出して引く (2 なら Z16、4 なら Z24S8)。
- 39 CLEAR: `mask` が 0・未知の bit は INVAL。
- 42: 開いている query は 1 つ (開いている間の BEGIN、開いていない id の op 1、開いている id の op 4 は INVAL)。束の終わりで開いたままなら INVAL。op 1・2・4 の id は、持ち主が呼び手か、この束の前の記録で取った物。op 5 は id を見ない。持ち主を書くのは `emit` が 0 を返した後。

### 2.3 COPY (38 の op 1) — RAW の面への道・縮めて出す・mip を作る
- 矩形の単位は画素。圧縮の形式は 4 の倍数で、面の右端・下端だけ端数を許す。負・はみ出し・0 は INVAL (切らない)。
- 許す組。それ以外は INVAL、装置に道が無い時は NOSYS。

| 組 | 条件 |
|---|---|
| 同じ形式・等倍 | 線形 ↔ 線形、線形 ↔ RAW。両方 RAW は色だけ。重なりは INVAL |
| 多標本 → 1 標本 | 色だけ、同じ形式、等倍 (画素の数で数える)、filter は見ない |
| 拡大縮小 | 565・XRGB・ARGB・L8 の同じ形式、1 標本。mip を作る時に使う |

- 置き場は VRAM・GART。先は VRAM。**画面へ出す時**は、1 標本・線形の XRGB か 565 の面へ COPY → 2D の COPY (窓) か `gfx2_flip` (全画面、面に SCANOUT の用途を足して作る)。
- 1 標本・線形の面は `TARGET | SCANOUT` で作れる (直に描いて flip できる)。
- 段・面・枚の範囲は 38 と同じ。矩形はその段の大きさ (`gfx2_3d_ref_size`) の中。BUFFER・SYSMEM・先が GART は INVAL。等倍は `sw = dw` かつ `sh = dh`。標本の数は元と先が同じか、先が 1。「重なり」は同じ面・段・面・枚で矩形が交わる時 (拡大縮小も同じ)。同じ面の別の段への COPY (mip を作る) は通る。圧縮は x・y が 4 の倍数、w・h は 4 の倍数か段の端まで。COPY は描き先・状態が無くても通る。

### 2.4 query (42)
- 32 個の id は adapter ごとに 1 組。中核が `u32 query_owner[32]` を持ち、BEGIN・時刻の op で空きなら取る。違う持ち主なら INVAL。終了の時に中核が 0 に戻す。
- 結果は束をまたいで残る。同じ id の BEGIN で消える。`wait` = 0 で未完了なら ready = 0。`wait` = 1 は `a->fence.issued` を待ってから読む。結果の束は何も積まない。
- 条件つきの描画 (op 4) は、終わった id に限る (同じ束でもよい。装置が待つ)。束の終わりで外れる。

### 2.5 装置の値 (PROP 9、束には入れない)

| item | 値の単位 | 範囲 (head か装置か) | 書き |
|---|---|---|---|
| 1 温度 | 1/1000 °C、符号つき | 装置 | INVAL |
| 2 ファン | %。書きの 0xffffffff = 自動 | 装置 | 0〜100、VBIOS の下限より下は INVAL |
| 3 コアのクロック・4 メモリのクロック | kHz | 装置 | VBIOS の段の表にある値だけ。ほかは INVAL |
| 5 電圧 | µV | 装置 | VBIOS の電圧の表にある値だけ |
| 6 彩度 | 0〜255、既定 0 | head | 可 |
| 7 輪郭 | 0〜63、既定 0 | head | 可 |
| 8 性能の段 | 段の番号 | 装置 | 0〜段の数 − 1 |

- 無い物は NOSYS (Rage は全部、GF も VBIOS に表が無ければ NOSYS)。1〜5・8 の head は 0。
- 書くのは画面の持ち主だけ (違えば BUSY)。中核は最初の書きの前の値を控え (`prop_saved[9]`・`prop_dirty`)、持ち主の終了で書き戻す。
- クロックを替える時は、後端が輪を空にしてから行う (今の `gf5_perf_select` の順のまま)。

## 3. 固定の頂点と固定の fragment (両機種で同じ結果)

**頂点の並び** (LE、`lang` 0 の頂点の段はこれだけ):

| byte | 中身 | GFX2_3dAttr |
|---|---|---|
| 0 | F32 × 4: x、y (画素)、z (0〜1)、1/w | slot 0・F32・4 |
| 16 | 色 0xAARRGGBB | slot 3・BGRA8・4 |
| 20 | 霧の係数 << 24 \| 鏡面 0xRRGGBB (係数 255 = 霧なし) | slot 4・BGRA8・4 |
| 24 | F32 × 2: s、t | slot 8・F32・2 |
| 32 | F32 × 2: s2、t2 (幅 40 の時だけ) | slot 9・F32・2 |

幅は 32 (texture 0・1 枚) か 40 (2 枚)。2 枚の時は必ず 40。ライブラリは y に `caps.y_bias_256` / 256 を足す (GF = 0)。画素の中心は (x + 0.5, y + 0.5)、texel の中心も +0.5。
33 の scale・translate・znear・zfar は固定の頂点では見ない。

**固定の fragment**: C = 頂点の色。段 0、1 の順に、texture があれば重ねる (T = texel、E = env_color、α の無い形式は T.a = 1、L8 は RGB = L)。

| env | RGB | α |
|---|---|---|
| 0 掛ける | C × T | C.a × T.a |
| 1 置き換え | T | T.a |
| 2 decal | C × (1 − T.a) + T × T.a | C.a |
| 3 混ぜる | C × (1 − T) + E × T | C.a × T.a |
| 4 足す | min(C + T, 1) | C.a × T.a |

続けて、SPECULAR なら RGB に鏡面の RGB を足して 1 で止める → FOG なら RGB = f × RGB + (1 − f) × 霧の色 (f = 霧の係数 / 255) → α の比べ・深度・混ぜ。
KEY なら、段 0 の texel の RGB (8 bit に広げた値) が `key` と等しい画素を捨てる。565 は上位の bit の繰り返しで 8 bit に広げる。

頂点と fragment の lang は別々に選べる。固定の頂点の出力は hpos・col0・col1 (α = 霧)・tex0・tex1 で、lang 1 の fragment はこれを読む。lang 1 の頂点と固定の fragment を組む時は、頂点が同じ 5 つを出す。

## 4. GeForce 6200 (NV44A、class 0x4497) への訳

### 4.1 能力の答え
`tier3d` 3、`vs_version = ps_version = 1`、`max_tex_w = h = 4096`、`max_tex_d` 512、`max_tex_stages` 16、`max_streams` 16、`max_rt` 4、`max_aniso` 16、`max_vp_const` 468、`max_samples` 4、`max_prim` 65535、`max_index` 65535 (32 bit の index は値の上限 0xffffff)、`max_inline_words` 16000、`y_bias_256` 0。
欄は `gf_v2_ops.c` の `caps` に置き、**その機能の段が入った時に埋める** (段の表の「能力」)。途中の版で嘘を言わない。`tier3d_now` は G5b まで 0 (それまでの段は束の `check` の前で断られ、ライブラリは CPU の道のまま)。G5b で 1・lang 0・2 枚、G6 で lang 1・16 枚。

### 4.2 土台 (G1a・G1b)

| 順 | する事 |
|---|---|
| 1 | GF/push.c に `int gf2_reserve(struct gf2_chan *, u32 words, u32 dl_us)` を足す。空きを待って 1 回だけ故障を見る。続く `gf2_emit` は、予約の残りの中なら空き待ちも故障の検査もしない。予約は 1 回 8192 語まで (輪の半分より小さい事を G1a で確かめる) |
| 2 | VRAM の予約 `gf3d.area` 1 MiB (固定の fragment の置き場、1 枠 1024 B × 1024) と、notifier の領域 4 KiB (query 32 × 32 B、その後ろに fence) を `gf_vram_reserve` で取る。取れなければ `tier3d_now` = 0 のまま動く |
| 3 | GART の DMA の object を、3D の object より前に作る。`GF2_GR_SWZSURF` (0x309e) と `GF2_GR_CURIE` (0x4497) を `gf2_gr_object_new` で作り、Curie は subc 7 に結ぶ。swizzle の面は subc を固定で持たず、SIFM の相手 (surface の欄) として渡す |
| 4 | 0x0180 から 13 語: notify、TEXTURE0 = VRAM、TEXTURE1 = GART、COLOR1 = VRAM、0、COLOR0 = VRAM、ZETA = VRAM、VTXBUF0 = VRAM、VTXBUF1 = GART、FENCE、**QUERY (空にすると PGRAPH の割り込み 0x80 で輪が閉じる)**、0、0。0x01b4 に COLOR2・3 = VRAM (M nv30_screen.c:627-640) |
| 5 | 初期の語: 0x1450 = 4、0x1ea4 = {0x10, 0x01000100, 0xff800006}、0x1fc4 = 0x06144321、0x1fc8 = {0xedcba987, 0x6f}、0x1fd0 = 0x00171615、0x1fd4 = 0x001b1a19、0x1ef8 = 0x0020ffff、0x1d64 = 0x01d300d4、0x03b0 = 1 << 20、0x1da4 = 0 (M:660-689) |

輪を作り直した時も 3〜5 をもう一度行う (`gf3_init` の終わりから `gf3d_init` を呼ぶ)。状態は束の頭で毎回既定を積むので、ほかに積み直す物は無い。

### 4.3 束の実行 (gf3d_list.c の `gf3d_check`・`gf3d_emit`)
`gf3d_check(g, ext)`: 影 (1 冊目 §3.3 の `struct gfx2_3d_state`) を既定から進め、§4.4〜4.8 の NOSYS を全部ここで出す。積む語の数と、要る固定の fragment の数を出す。積まない。
`gf3d_emit(g, ext)` は 3 回に分ける:
1. **固定の fragment**: 記録を 1 回なめ、DRAW ごとに (env・形式の α の有無・鍵・霧・鏡面・定数の色) から語を作る。直前と同じなら同じ枠。違えば次の枠。n 個 + 今の位置が 1024 を超えるなら、前に出した fence を待って位置を 0 に戻す。1 束の n は 64 KiB ÷ 120 B で 546 までなので、束の途中で一周しない。`gf3_ifc` で `gf3d.area` へまとめて送り、0x0110 = 0 (GPU の中の待ち) を 1 回積む。
2. **既定**: 全部の状態を既定で積む (texture 16 枚の無効、MRT、query の条件を外す、を含む)。0x1710 = 0、TEX_CACHE_CTL 0x1fd8 = 2 と 1、R1718 = 0 を 3 回。
3. **記録の順に**: 状態の記録は影だけ。32・39 の前に、変わった組を積む。`38` を積み直した後の最初の DRAW と COPY の後には、0x0110 = 0 とキャッシュの 3 組をもう 1 度積む (同じ束で描いた面を texture に読むため)。

束の終わりの片付けは無い。2D の object は別の subc で、3D の状態と混ざらない。描いた面を後の 2D が読む時は fence の番号が後なので、輪の順で足りる (0x0110 = 0 を束の最後に 1 回積む)。

### 4.4 描き先・消し・枠 (G2)
- RT_HORIZ・VERT・FORMAT (0x0200〜)、COLOR0 の pitch 0x020c・offset 0x0210、ZETA の offset・pitch 0x022c、COLOR1 0x0218・0x021c、COLOR2・3 の pitch 0x0280・0x0284・offset 0x0288・0x028c、VIEWPORT_TX_ORIGIN 4 語、RT_ENABLE 0x0220 (bit 0〜3、2 枚以上は bit 4 も)。順は M nv30_state_validate.c の framebuffer。
- 形式: 565 = 3、XRGB = 5、ARGB = 8、RGBA16F = 0x0b、RGBA32F = 0x0c、R32F = 0x0d。深度: Z16 = 1、Z24S8 = 2。並び: 線形 1、swizzle 2 (log2 の幅・高さを bit 16・24)。2 標本 0x3000、4 標本 0x4000。**片方しか無い時は、もう片方の形式を同じ bit 幅の物で埋める。**
- offset は 64 byte の倍数。小さい mip で 64 に揃わない段を描き先にするのは NOSYS (COPY で置く)。
- 浮動小数点の描き先は、実機 (X1c) で描けた形式だけ `layout` が受ける。それまで TARGET では NOSYS。
- 固定の頂点の時: translate = 0、scale = 1、深度 0〜1 (M nv30_transfer.c の blit と同じ作り)。0x0a20 から 8 語、0x0394 から 2 語、VIEWPORT_HORIZ・VERT 0x0a00。scissor 切 = 0x10000000 を 2 つ。
- CLEAR: 0x1d8c から 深度と stencil の語 (深度 << 8 | stencil)、色 (描き先の形式へ詰める)、mask。stencil を消す時は STENCIL_ENABLE = 0、書き mask = 0xff を先に。

### 4.5 頂点と図形 (G3)
- 面の頂点: VTXFMT 0x1740 + 4i = stride << 8 | count << 4 | type、VTXBUF 0x1680 + 4i = offset (GART は bit 31)。使わない slot は count 0 の F32 (値 2)。
- BEGIN_END 0x1808 = prim → 図形 → 0。index 無しは VB_VERTEX_BATCH 0x1814 (非増分) に `(n − 1) << 24 | start` を 256 ずつ。index ありは、奇数の 1 個を 0x1810、残りを 2 個ずつ 0x180c (16 bit)。32 bit の index は 0x1810 だけ。NV44 では index を命令に埋める (装置に VRAM から読ませる道は M も NV40 だけ)。
- 埋めた頂点は VERTEX_DATA 0x1818 (非増分) に、slot の昇順で。`gf2_emit` 1 回は 2047 語までなので、頂点の境目で割る (図形は切らない)。
- restart は 0x1dac = 1、0x1db0 = 番号。
- **固定の頂点プログラム** (0 番地から。512 の後ろ 16 命令の場所に置き、lang 1 のプログラムを消さない):

| # | 命令 | |
|---|---|---|
| 1 | RCP t0.w = in0.w | w = 1 / rhw |
| 2 | MUL t0.xyz = in0.xyz, t0.w | |
| 3 | MOV o[hpos] = t0 | (x·w, y·w, z·w, w)。割った後に画面の座標へ戻る |
| 4 | MOV o[col0] = in3 | |
| 5 | MOV o[col1] = in4 | α = 霧の係数 |
| 6 | MOV o[tex0].xy = in8 | |
| 7 | MOV o[tex1].xy = in9 / 終わり | |

  語の作り方は M nvfx_shader.h の欄と、動いている 2 命令 `mov o[hpos],in0` = 401f9c6c 0040000d 8106c083 6041ff80、`mov o[tex0],in8; end` = 401f9c6c 0040080d 8106c083 6041ff9d を元にする。RCP は scalar の欄 2、MUL は vector の 2、MOV は 1。
  VP_ATTRIB_EN 0x1ff0 = 使う slot の bit、VP_RESULT_EN 0x1ff4 = bit 0 col0、1 col1、14 tex0、15 tex1。ENGINE 0x1e94 = 0x103。
- lang 1 の頂点: 0x1e9c に番地 0、0x0b80 に 4 語ずつくり返し、0x1ea0 = 0、in_mask・out_mask をそのまま。words が 496 命令を超える時は固定の置き場を壊すので、次に固定を使う前に積み直す (影に「固定を置いてある」の 1 bit)。

### 4.6 状態 (G4)

| 記録 | 訳 |
|---|---|
| 比べ (深度・stencil・α) | 0x0200 + 値 |
| stencil の op | 0 → 0x1e00、1 → 0、2 → 0x1e01、3 → 0x1e02、4 → 0x1e03、5 → 0x150a、6 → 0x8507、7 → 0x8508 |
| 混ぜの係数 | 0・1 はそのまま、2〜10 は 0x0300 + 値 − 2、11〜14 は 0x8001〜0x8004 |
| 式 | 0 0x8006、1 0x8007、2 0x8008、3 0x800a、4 0x800b |
| logic op | 0x1500 + 値 |
| 塗り方 | 塗り 0x1b02、線 0x1b01、点 0x1b00。捨て: 表 0x0404、裏 0x0405、両方 0x0408 |
| 表の向き | NV40 の時計回り 0x0900・反時計回り 0x0901。画面の y が下向きなので、どちらが要るかは G3 の最初の三角形で見て、定数 1 つで決める |
| mask_off | bit 0〜3 = 描き先 0 の R・G・B・A、4〜15 = 1〜3。反転して COLOR_MASK と MRT の mask へ |
| 描き先ごとに混ぜない | MRT_BLEND_ENABLE 0x036c |
| 線の太さ | LINE_WIDTH = 値 (単位が同じ 1/8)、点は F32 をそのまま |
| 深度を止める | DEPTH_CONTROL 0x1d78 = 切 1 / 入 0x10 |

積む順は M nv30_state.c の blend・zsa・rasterizer の列。logic op と混ぜを両方立てた時は INVAL でなく logic op が勝つ。描き先が浮動小数点で混ぜる時は NOSYS。

### 4.7 texture (G5a・G7a・G7b) と fragment (G5b・G6)
- TEX_OFFSET 0x1a00 + 32i から 8 語: 位置、形式、端、入 (bit 31 | 最小 << 19 | 最大 << 7 | 異方性)、成分の並び、filter、大きさ (w << 16 | h)、縁の色。TEX_SIZE1 0x1840 + 4i = 深さ << 20 | pitch。
- 形式の語: 番号 (L8 1、ARGB1555 2、4444 3、565 4、8888 5、DXT1/3/5 6/7/8、AL88 0x0b、Z24 0x10、Z16 0x12、GR16 0x15、RGBA16F 0x1a、RGBA32F 0x1b) << 8 | NO_BORDER | 次元 | 0x8000 | 段の数 << 16、線形なら 0x2000、texel の座標なら 0x4000、CUBE の旗、GART なら DMA1。並びの語は M nv30_format.c の行のまま。
- 端 = wrap + 1 を s・t・r に。比べ (COMPARE) の番号は別の順: 0→0、1→4、2→2、3→6、4→1、5→5、6→3、7→7 (XML nv30_tex_comp)。sRGB は端の語の bit 20〜22。
- filter: 縮小 = 1 + min + 2 × mip、拡大 = 1 + mag、| 0x2000 | (lod_bias の下 13 bit)。RGBA16F・RGBA32F・R32F の min・mag = 1 は NOSYS。
- COMPARE なしで深度を読む時: Z16 は AL88、Z24 は GR16 の形式で読む (M nv30_texture.c)。
- **固定の fragment** の組み方 (上から並べ、最後の命令に終わりの bit。語の欄は M nvfx_shader.h):
  鍵: TEX r1 = tex0; ADD r2.xyz = r1 − K; SLT r2.xyz = |r2|, 1/512; MUL r2.x = r2.x·r2.y; MULC = r2.x·r2.z; KIL (GT)。→ 段 0: TEX、env の式 (MUL・MOV・MAD・LRP・ADD の 1〜2 命令、足すは飽和つき) → 段 1 → 鏡面: ADD 飽和 → 霧: LRP。結果は r0。
  定数 K・E・霧の色は命令の直後の 4 語。0〜255 → F32 は整数で作る:
```c
static u32 gf3d_unorm8(u32 v)              /* v / 255 の F32。浮動小数点を使わない */
{
    u32 e = 0, n = v;
    if (!v) return 0;
    while (n < 255) { n <<= 1; ++e; }
    return ((127 - e) << 23) | (((n << 23) / 255) & 0x7fffff);
}
```
- FP_ACTIVE_PROGRAM 0x08e4 = 位置 | 1 (VRAM) か 2 (GART)、FP_CONTROL 0x1d60 = temp の数 << 24 (2 未満は 2) | KIL を使うなら 0x80、0x0b40 から 8 語 = 0。**fragment の語や定数を書き直した時は、0x08e4 をもう 1 度積む** (`gf3d_emit` は DRAW の前に fragment が影で変わっていれば必ず積む)。
- lang 1 の fragment の定数も語の中にある。ライブラリは定数の組ごとに BUFFER の別の位置へ置き、`36` を積み直す。同じ束の前の DRAW が読む位置を書き換えない (面は lock 中なら BUSY なので、前の束の分は lock が待つ)。

### 4.8 面の並び (`gf3d_layout`)・COPY・MSAA・query (G7a・G7b・G8)

| 面 | 並び |
|---|---|
| BUFFER | 線形。256 byte 境界 |
| 圧縮 | 段ごとに詰める (pitch = ⌈w/4⌉ × 8 か 16)。RAW でない。線形の旗は立てない |
| 2 の累乗で走査でない 1 標本 | swizzle。段を詰めて並べる。RAW。**G7b が入るまでは次の行の線形で答える** (中身を入れる道が無い) |
| 上のほか (2 の累乗でない・MSAA・SCANOUT・`tiling`) | 全段で同じ pitch (64、SCANOUT は 1024 の倍数)。段を縦に積む。RAW でない。MSAA だけ RAW |
| CUBE | 1 面の全段を 128 に揃えて 6 面 |
| VOLUME | 段ごとに 枚 × slice_bytes。CUBE・VOLUME は 2 の累乗だけ |
| MSAA | 2 標本は幅 2 倍、4 標本は幅・高さ 2 倍。段は 1 |
| `tiling` = 1 | 2D・1 段・線形で、pitch を tile の表の幅へ切り上げ。`gf5_tile_find` → `gf5_tile_set` を `gf_v2_alloc` の中で (輪を空にしてから)、`gf5_tile_clear` を release で。枠が無ければ NOSPC、途中で失敗したら `gf_vram_release` して最初の失敗を返す |

段の数の上限は 13 (VOLUME は 10)。

| COPY | 道 |
|---|---|
| 線形 → 線形、等倍 | `gf3_m2mf` (2047 行ずつ) |
| 線形 → swizzle (1・2・4 byte) | SIFM の先を class 0x309e に。先の幅・高さ ≤ 2048。元を 1024 角に割る。幅か高さが 2 未満の段は SIFM が受けないので、並びの順に詰めた 1 行として `gf3_ifc` で送る (元は GART だけ、`GFX2_REF_CPU`) |
| 線形 → swizzle (8・16 byte: 浮動小数点) | 元は GART だけ。後端が CPU で並べ替えて (x と y、VOLUME は z の bit を互い違いに) `gf3_ifc` で送る。元の参照に `GFX2_REF_CPU` (1 冊目 §3.3) |
| swizzle → 線形、VOLUME | 四角を 1 枚描く (M nv30_transfer.c の nv30_transfer_rect_blit)。色と、色の形式で読める深度 |
| 拡大縮小・多標本 → 1 標本 | SIFM の双線形。元を 1024 角に割り、始点は 12.4 で継ぐ。多標本は元の幅・高さを標本の倍で渡す |

- 後の 3D の前に、M2MF の後は NOP と OFFSET_OUT を積む (条件つきの描画が壊れるため、M nv30_transfer.c)。
- query: 0x17c8 = 1 → 0x17cc = 1 → 描く → 0x1800 = 1 << 24 | 枠の位置 → 0x17cc = 0。時刻は 0x1800 だけ。枠は 32 B: [0]・[1] = 時刻、[2] = 数、[3] の上位 byte が 1 の間は未完了。積む前に CPU から [3] = 0x01000000 を書く。条件: 0x0110 = 0 → 0x1e98 = 0x02000000 | 位置、外す = 0x01000000。
- 点の sprite 0x1ee8 = 1 | sprite << 8。模様 0x147c = 1、0x1480 から 32 語。多標本の旗と sample mask は MULTISAMPLE 0x1d7c。

### 4.9 2D の命令を 3D の四角で (G9b、gf3d_quad.c)
`check` が受ける物: ALPHA (一定・画素の α)、COPY + SRCKEY、COMPOSITE (拡張 2)、動画の写し (拡張 7、NV12・bicubic・色の行列)、先の鍵つきの写し (§5 の重ね合わせ)。
作り: 上の `gf3d_target`・`gf3d_texture`・固定の頂点を呼び、fragment だけ別の決まった語 (α は混ぜの回路、鍵は §4.7、NV12 は Y と C の 2 枚 + 行列の 3 行、手本 XN nv40_xv_tex.c)。座標は埋めた頂点の 4 つ (帯)。元が DRAW の別名・INDEX8・GART の先は NOSYS。先と元が同じ面は NOSYS。

## 5. Rage 128 Pro への訳 (R8a〜R8d、前提は送りの口 `r128_send`)

能力: `tier3d` 1、lang 0、`max_tex_w = h` 1024、2 枚、`max_rt` 1、`max_streams` 1、`max_samples` 1、`max_prim` 65535、`max_index` 65535、`max_inline_words` 4092、`y_bias_256` 0 か 32 (R8b で決める)、`gart_bytes` は R4c の前は 0。

| 段 | 束の中の訳 |
|---|---|
| R8a | `layout`: 色の描き先 = 線形 (幅は 8 画素、位置は 32 byte の倍数)、深度 = RAW。束の頭: 2D → 3D (HW2 §7.7)、初期の 15 語 (§7.2)。描き先 = DST_PITCH_OFFSET_C と DP_GUI_MASTER_CNTL_C、深度 = 1c90・1c94・1c98。scissor = 1c88・1c8c (右下は含む)。CLEAR = PAINT_MULTI (§7.6)、深度は形を偽って `Z` のタイルの bit を立てる。色の mask つきの CLEAR は DP_WRITE_MASK。束の終わり: 3D → 2D |
| R8b | 埋めた頂点 = 2500、面 (GART) の頂点 = 2300。32 B の形の bit = 1 \| 8 \| 0x40 \| 0x80、40 B は + 0x100。prim: 1→1、2→2、4→3、5→4、7→5、6→6、ほか NOSYS。y の 0.125 は WINDOW_XY_OFFSET の小数で足せるかを最初の三角形で見て、足せれば `y_bias_256` = 0、足せなければ 32 |
| R8c | texture の `layout`: 2 の累乗・正方形でなくてよい・1024 まで・11 段、段は 32 byte 境界、番地の表は小さい段から (§7.4)。線形 = RAW でない。形式 1555 3、565 4、8888 6、L8 8、4444 15。端 = wrap (0〜3)。縮小 = min・mip の組 (0 最近傍、1 双線形、2〜5 mip)。env は COMBINE_CNTL_C (手本 F r128_state と M r128_texstate.c)。鍵 = 1ca4・1ca8 の比べ。書いた後は 1c9c の bit 23 |
| R8d | 深度の比べは順が違う: 0 0、1 1、2 3、3 2、4 5、5 6、6 4、7 7。stencil の op 0〜5 はそのまま、Z24S8 の時だけ。混ぜの係数 0〜10 はそのまま (1ca0)。式は 0 と 3。霧 = 1cac と鏡面の α。捨て方・平ら・滑らか・表の向き = PM4_VC_FPU_SETUP。模様は F r128_state.c:1226 |

**Rage が NOSYS と答える物**: 36 の lang 1、37、42、35 の CUBE・VOLUME・異方性・COMPARE・SRGB・UNNORMALIZED・wrap 4〜7、段ごとに別の LOD の範囲、38 の色 2 枚目以降・多標本・深度の COPY・RAW への COPY、33 の線/点の塗り・多標本・sprite・切り落としの面・点と線の太さ・ずらし・滑らかな線、40 の裏の組と範囲・op 6・7、41 の RGB と α で別の係数・式 1・2・4・係数 11〜14・logic op、index 32 bit・restart、`tiling`、6、9。
深度の面は RAW。texture を使う時は 1/w が要る (並びに必ず有る)。texture が 0 枚でも並びは 32 B のまま。

## 6. MPEG (6) — 1 記録 = マクロブロック 1 つ (4:2:0)

```c
typedef struct {
    GFX2_ExtHeader h;                      /* bytes = offsetof(coeff) + 128 × (cbp の立っている bit の数) */
    GFX2_VideoFrame dst, src[2];           /* src[0] 前、src[1] 後。使わなければ sid 0 */
    unsigned long mbx, mby, picture, dct, pred, stage, scale;   /* 値は今の GFX2_MPEG_*。装置は stage = DEQUANT だけ */
    unsigned long cbp;                     /* bit 5〜2 = Y0〜Y3、1 = Cb、0 = Cr */
    GFX2_MpegTap tap[2][2];                /* 輝度の半画素。色差は 2 で割り、0 の向きへ丸める */
    unsigned char matrix[2][64];           /* [0] 輝度 [1] 色差。LEVEL だけ。ほかは 0 */
    signed short coeff[6][64];             /* 立っている block だけを前から詰める。並びは行の順 (zigzag を戻した後) */
} GFX2_MpegMacroblock;
```
- `check` の欄は消す (束の `check` を使う)。束の外で渡すと INVAL。
- 装置で通る条件: dst と使う src が NV12・VRAM・線形・pitch が同じ・64 byte 境界、`stage` = DEQUANT、`picture` = FRAME。ほか (場の絵、YV12) は NOSYS → ライブラリが今の SW で解く。場の絵は手本に「Untested」とあるので装置へ出さない (決めの理由)。
- 入口 `int gfx2_mpeg_macroblocks(GX *, const GFX2_MpegMacroblock *const *, unsigned long n)`: LEVEL は `mpeg_iq` で DEQUANT に直す → 束に詰める (1 束 64 KiB) → `check` = 1 で聞く → HW なら出す、違えば block ごとの今の `restore` を 6 回まで回す。**`gfxdiag mpeg` と再生は同じ入口を通る。**
- こまの面: `gfx2_video_frame_create` に pool の引数を足し、束の `check` が HW の装置では VRAM を選ぶ。

**GF の実行** (G10a・G10b。手本 NM):
1. G10a: class 0x3174 の object、文脈 264 語 (0x78 の語 = 0x02001ec1)、PMPEG の割り込みを開け、最初の結びと DMA の method (0x190・0x1a0・0x1b0) を割り込みの中で処理する。GF/gr.c の許可表は PGRAPH 用なので、PMPEG の object は別の関数 `gf_mpeg_object_new` で作る。
2. G10b: 命令の面 32 KiB・係数の面 256 KiB を GART に 2 組ずつ (カーネルの持ち主)。束の 6 を続けて読み、輝度・色差の順に動きの頭と dct の頭、係数 `値 << 16 | i × 2` (最後の語に | 1、空の block は 1) を並べる。面が溢れるか束が終わったら CMD_OFFSET・DATA_OFFSET・EXEC を積み、組を替える。替える先の組の fence を待つ。使う面は 1 組 8 枚まで。
3. 3D・2D と混ざる時: 束の中の 6 の列の前後に、fence の代わりの待ち (PMPEG の終わりの割り込みの数) を置く (効くかは X1e)。GART の面は CPU が書いた後に `gfx2_cpu_end` と同じ掃きをする (x86 では空)。
- 束での受け付けは C5b から。長さは `offsetof(coeff) + 128 × (cbp の下 6 bit の立っている数)`。`dst.p[]` は W、`src[].p[]` は R、sid 0 は無し。`gen` が面と違えば STALE。

## 7. ライブラリ libos32g3d (L1〜L5)

### 7.1 公開の口 (sdk/include/os32/os32_g3d.h、段 L1 が置く)
```c
typedef struct G3D G3D;
typedef struct { float x, y, z, rhw; unsigned long color, spec; float s, t, s2, t2; } G3D_TLV;     /* 40 B。CPU の並び */
typedef struct { float x, y, z, nx, ny, nz; unsigned long color; float s, t, s2, t2; } G3D_Vertex;
typedef struct { float m[4][4]; } G3D_Mat;                                                         /* 行 × 列、列ベクトル */
typedef struct { unsigned long kind /* 0 平行 1 点 */; float pos[3], color[3], ambient[3], range; } G3D_Light;
typedef struct { float ambient[4], diffuse[4], specular[4], power; } G3D_Material;
#define G3D_ROUTE_CPU 0
#define G3D_ROUTE_FIXED 1
#define G3D_ROUTE_PROGRAM 2
int g3d_open(GX *g, int w, int h, G3D **out);         /* CPU が足りなければ OS32_ERR_NOSYS */
int g3d_close(G3D *d);
int g3d_info(G3D *d, unsigned long *route, GFX2_Caps *caps);
int g3d_state(G3D *d, const GFX2_ExtHeader *record);  /* 33・35・36・37・38・40・41 をそのまま渡す。影に写し、次の束へ */
int g3d_texture(G3D *d, const GFX2_SurfaceSpec *spec, unsigned long *id);   /* 35 の sid に入れる番号 */
int g3d_upload(G3D *d, unsigned long id, unsigned long level, unsigned long face, unsigned long slice, const void *pixels, unsigned long pitch);
int g3d_mipmaps(G3D *d, unsigned long id);
int g3d_free(G3D *d, unsigned long id);
int g3d_clear(G3D *d, unsigned long mask, unsigned long argb, float depth, unsigned long stencil);
int g3d_draw_tlv(G3D *d, unsigned long prim, const G3D_TLV *v, unsigned long n, const unsigned short *index, unsigned long ni);
int g3d_draw(G3D *d, unsigned long prim, const G3D_Vertex *v, unsigned long n, const unsigned short *index, unsigned long ni);
int g3d_matrix(G3D *d, unsigned long which /* 0 model-view 1 投影 */, const G3D_Mat *m);
int g3d_lights(G3D *d, const G3D_Light *l, unsigned long n /* 8 まで */, const G3D_Material *m);
int g3d_flush(G3D *d);
int g3d_present(G3D *d, int x, int y);                /* 窓: 2D の COPY。全画面: flip */
```
- `g3d_state` 1 本で全部の状態を渡すので、状態の種類ごとの関数を作らない。sid の欄はライブラリの番号で、ライブラリが面の sid に替える。
- 束: 影を頭に付け (約 1.5 KB)、頂点は GART の BUFFER の面 4 枚 (各 256 KiB) を回して使う (次の面の lock がその面の fence を待つ。`gart_bytes` = 0 なら束に埋める)。溢れたら `g3d_flush`。帯・扇・折れ線を `max_prim`・`max_inline_words` で切る時は、帯は偶数の境目、扇は中心、折れ線は最後の点を次に持ち越す。index は `gart_bytes` = 0 の Rage では展開する。
- 道 (CPU・固定・プログラム) は `g3d_open` で決めて変えない。装置が断る組み合わせなら `g3d_draw` か `g3d_flush` が NOSYS を返す。何も積まれていないので、アプリは状態を替えて同じ物を出し直せる。同じ絵の中で道を混ぜない。
- `g3d_present`: 画面が 565・XRGB なら同じ形式の面へ COPY か直に。INDEX8 の画面では READBACK → GX の色の写し (`gfx2_draw_put` の形式の変換) で出す。

### 7.2 CPU の描き手の範囲 (L3a・L3b)。**Rage の列と同じ**で、これより広げない

| 物 | 範囲 |
|---|---|
| 使う条件 | `gfx2_ext_caps(43).now_sw` = 1 (MMX Pentium 以上、PowerPC は常に) かつ `now_hw` = 0 |
| 色の置き場 | SYSMEM の面 (565 か XRGB)。SDK の lock で触る。深度 (u16 か u32)・texture はライブラリのメモリ |
| 図形 | 点・線・折れ線・三角形・帯・扇。固定の頂点と固定の fragment だけ |
| 塗る規則 | 左と上の辺を含む。画素の中心で採る。s・t・色は 1/w で補正 (s・t は 16 画素ごとに割り、間は直線)、z は直線 |
| texture | 2 の累乗・1024 まで・2 段・形式 1555 565 4444 8888 L8・端 0〜3・最近傍/双線形・mip 無し/最近傍/線形 (LOD は三角形ごとに 1 つ) |
| env・鏡面・霧・鍵 | §3 のとおり |
| 深度・stencil | Z16・Z24S8、比べ 0〜7、op 0〜5 |
| 混ぜ | α の比べ、係数 0〜10、式 0・3、成分の mask |
| 枠 | scissor・viewport・捨て・平ら/滑らか・模様 |
| MMX | 使わない (最初の版は C だけ)。所要を見て L3b の後で決める |

### 7.3 NV40 の組立て (L4a・L4b)
`int g3d_asm(unsigned long stage, const char *text, GFX2_3dProgram *head, unsigned long *code, unsigned long max_words, G3D_AsmConst *consts, unsigned long *nconst);`
- 文: 1 行 1 命令 `OP[.sat] dst[.mask], src[.swz] ...`。源は `r0`〜`r31`・`in.<名>`・`c[n]` (頂点)・`{a,b,c,d}` か `name` (fragment の定数)・`tex2D/3D/cube unit`。`!name = {..}` で名前つきの定数。
- 頂点の命令: MOV MUL ADD MAD DP3 DP4 DPH DST MIN MAX SLT SGE RCP RSQ EXP LOG LIT BRA CAL RET。fragment: MOV MUL ADD MAD DP3 DP4 DST MIN MAX SLT SGE SLE SGT SNE SEQ FRC FLR KIL TEX TXP TXB TXL DDX DDY RCP RSQ LG2 EX2 LRP POW NRM IF ELSE ENDIF REP。欄は M nvfx_shader.h。
- 出力: `head` の words・in_mask・out_mask・control を埋める。`consts` は fragment の定数の名前と語の位置。書き直しは `g3d_fp_constant(G3D *, id, name, const float v[4])` で、次の空いた位置へプログラムごと写してから書く。
