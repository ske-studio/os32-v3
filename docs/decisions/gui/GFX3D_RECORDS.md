# 3D・動画・装置の値の記録と、Rage 128 への訳 (2 冊目)

> 状態: **確定**。1 冊目は [GFX3D_DESIGN.md](GFX3D_DESIGN.md) (HAL の形・土台の直し・段の表・受入)。
この冊は、公開のヘッダの全文、記録の意味、Rage 128 Pro (以下 Rage) への訳、MPEG の記録と入口を決める。GeForce 6200 (以下 GF) への訳は 3 冊目 [GFX3D_GEFORCE.md](GFX3D_GEFORCE.md) (以下「3g」、§4)、ライブラリは 4 冊目 [GFX3D_LIB.md](GFX3D_LIB.md) (以下「3l」、§7)。節の番号は 2〜4 冊目で通し。**動かして確かめた物は無い。**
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
#define GFX2_EXT_VIDEO_DECODE 10u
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
    GFX2_F32 scale[4], translate[4], znear, zfar;   /* lang 1 の頂点だけ。scale[0] = 0 なら変換なしで、頂点は画面の x・y・z と w (= 1 / rhw) を出す */
    long sx, sy; unsigned long sw, sh;     /* flags の SCISSOR の時だけ */
    unsigned long cull /* 0 無し 1 表 2 裏 3 両方 */, fill_front, fill_back /* 0 塗り 1 線 2 点 */;
    unsigned long clip_planes /* bit 0-5 */, sample_off /* 描かないサンプルの bit */;
    GFX2_F32 offset_factor, offset_units;  /* units の 1 は深度の最小の段の半分 */
    GFX2_F32 point_size;                   /* 0 = 1.0 */
    unsigned long line_width;              /* 1/8 画素。0 = 8 */
    unsigned long sprite;                  /* 点の sprite で置き換える texture 座標の bit 0-7。0 = 切 */
    unsigned long fog_color;               /* 0xRRGGBB。固定の fragment だけ */
    unsigned long stipple[32];             /* 行 y & 31 の語。bit 31 が左 (x & 31 = 0) */
    } GFX2_3dRaster;                                                                                  /* 33 */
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
    GFX2_3dAttr a[1]; /* n 個、その後ろに inline_words 語。sid = 0 の offset はこの語の先頭からの byte */ } GFX2_3dVertex;                                                    /* 34 */
typedef struct { GFX2_ExtHeader h; unsigned long unit, sid /* 0 = 外す */, wrap_s, wrap_t, wrap_r,
    min, mag /* 0 最近傍 1 双線形 */, mip /* 0 無し 1 最近傍 2 線形 */, aniso /* 0・1 = 切、2 4 6 8 10 12 16 */,
    border /* 0xAARRGGBB */, cmp, flags, key /* 0xRRGGBB */, env, env_color /* 0xAARRGGBB */;
    long lod_bias; unsigned long lod_min, lod_max; /* 1/256 段。lod_max = 0 は上限なし */ } GFX2_3dTexture;                      /* 35 */
#define GFX2_TX_UNNORMALIZED 1u            /* 座標が texel (2D、mip なし、端で止める系だけ) */
#define GFX2_TX_KEY 2u                     /* 固定の fragment の段 0 だけ。min = mag = mip = 0 だけ */
#define GFX2_TX_SRGB 4u                    /* 読む時に線形へ */
#define GFX2_TX_COMPARE 8u                 /* 深度の texture を r と cmp で比べる */
typedef struct { GFX2_ExtHeader h; unsigned long stage /* 0 fragment 1 頂点 */, lang /* 0 固定 1 NV40 の語 2 固定の変換と照明 (頂点の段、vs_version 2) */,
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
| os32_gfx2_mpeg.h `GFX2_MpegBlock` (この行だけ段 C5b) | `GFX2_MpegMacroblock` に替える (§6)。`gfx2_mpeg_block` は `gfx2_mpeg_macroblocks` に |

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
- 37 の定数は束の頭で既定に戻らない。束の中で 37 で置いていない番地の中身は決めない (ライブラリは使う番地を束ごとに置く)。
- 36 の欄の意味 (lang 1): 頂点の `in_mask` = 使う属性の slot の bit (bit i = slot i)、`out_mask` = 頂点が書く出力の bit (0 col0、1 col1、2・3 裏の col0・col1、4 霧、5 点の大きさ、6〜11 切り落としの面 0〜5、12・13 tex 8・9、14 + i = tex i。位置は bit なし)。fragment の `in_mask` = fragment が読む出力の bit (同じ並び)、`out_mask` の bit 0・1 = 色・深度を書く印 (後端は見ない)、`control` = 装置の FP_CONTROL の語そのまま (`g3d_asm` が作る)。頂点の `control` は 0。

### 2.2 各記録の検査 (「中核」= INVAL を出す。「後端」= NOSYS を出す。両機種の違いは 3g §4 と §5)

| 番号 | 中核が見る事 |
|---|---|
| 32 DRAW | 描き先があり、34 があり、prim 1〜10、count > 0。index 無し: 最大の番号 = first + count − 1。index あり: 面は SYSMEM か GART、同じ束で書かれていない、index_off + count × 幅 ≤ bytes。`first` は 0。中核が全部読み (restart の番号は除く) 最大の番号を出す。属性ごとに 64 bit で `offset + 最大の番号 × stride + 型の幅 × count ≤ 面の bytes`。頂点の数 ≤ `caps.max_prim` |
| 33 RASTER | 列挙の範囲、旗の未知の bit。viewport と scissor の値は見ない。描く範囲は使う時に `gfx2_3d_rect` (1 冊目 §3.3) で出す。負の始点・はみ出しは断らず、空になった 32・39 は何も描かずに 0 を返す |
| 34 VERTEX | n 1〜16、slot は昇順で重複なし、stride ≤ 255、count 1〜4 (BGRA8 は 4)、面は用途 BUFFER・置き場 VRAM か GART。sid = 0 は次の 2 つだけ: (a) 固定の頂点の並び (§3) で全部の属性が sid 0 → 埋めた頂点。inline_words = stride/4 × 頂点の数、≤ `caps.max_inline_words` (b) lang 1 で stride 0・F32 × 4 → 埋めた 4 語が定数の属性。sid ≠ 0 で stride 0 は INVAL |
| 35 TEXTURE | unit < `caps.max_tex_stages`、面は用途 TEXTURE。COMPARE は深度の形式だけ。段の範囲は面の levels で切る。段 1 は段 0 がある時だけ (固定の fragment の時)。35 で結んだ面が今の描き先と同じ面なら INVAL |
| 36 PROGRAM | lang 2 は頂点の段で `caps.vs_version` が 2 の時だけ (無ければ NOSYS)。sid 0・語なし。lang 1 は `caps.vs_version`・`ps_version` が 1 の時だけ (無ければ NOSYS)。頂点: sid 0、words は 4 の倍数で 4〜2048。fragment: 面は用途 BUFFER・VRAM か GART、offset は 64 の倍数、words は 4 の倍数で 4〜16384 語・面の中。**命令の中身は見ない** |
| 37 CONSTANT | count ≥ 1、first + count ≤ `caps.max_vp_const`。lang 2 の定数は first 0・count 10 + 3 × 光の数で、並びは [HAL_EMU_OFFLOAD_DESIGN](HAL_EMU_OFFLOAD_DESIGN.md) §8.2 |
| 38 TARGET | ncolor ≤ `caps.max_rt`、色か深度の少なくとも 1 つ、面は用途 TARGET、段・面・枚が範囲の中、全部の描き先の幅・高さ・サンプル数・tiling・RAW の有無が同じ、色が 2 枚以上なら形式も同じ。**色が 16 bpp なら深度は Z16、32 bpp なら Z24S8、ほかの幅の色に深度は付けられない** |
| 38 COPY | §2.3 |
| 39 CLEAR | mask が描き先に有る物だけ。浮動小数点の色は NOSYS (四角を描いて消す)。scissor が効く |
| 40・41 | 列挙の範囲、aref・ref・mask ≤ 255 |
| 42 QUERY | id の持ち主が呼び手 (§2.4)。op 2 は、束の中が op 2 だけの時に限る。`out` は書ける番地で 12 B |

欄ごとの範囲 (越えたら INVAL。書いていない欄は見ない):

| 番号 | 範囲 |
|---|---|
| 32 | prim 1〜10、count ≥ 1、index_bits 0・16・32、restart ≤ 1 |
| 33 | flags ≤ 0xffff、cull ≤ 3、fill_front・fill_back ≤ 2、clip_planes ≤ 0x3f、sample_off ≤ 0xf、sprite ≤ 0xff |
| 34 | n 1〜16、slot ≤ 15、type 0〜5・7、count 1〜4 |
| 35 | unit < min(`caps.max_tex_stages`, 16)。sid ≠ 0 の時: wrap_s・t・r ≤ 7、min・mag ≤ 1、mip ≤ 2、aniso は 0・1・2・4・6・8・10・12・16、cmp ≤ 7、flags ≤ 0xf、env ≤ 4。面は VRAM か GART |
| 36 | stage ≤ 1、lang ≤ 2 |
| 38 | op ≤ 1。op 0 は ncolor ≤ min(`caps.max_rt`, 4)。op 1 は filter ≤ 1 |
| 39 | mask ≠ 0、mask & ~0xf3 = 0 |
| 40 | flags ≤ 0x1f、zfunc ≤ 7、front・back とも func ≤ 7、ref・mask・wmask ≤ 255、fail・zfail・zpass ≤ 7 (back は flags の 8 が無くても見る) |
| 41 | flags & ~0xf0f = 0、afunc ≤ 7、aref ≤ 255、係数 4 つ ≤ 14、式 2 つ ≤ 4、logic ≤ 15、mask_off ≤ 0xffff |
| 42 | op ≤ 5、id ≤ 31 (op 5 は見ない)、wait ≤ 1。`out` は op 2 の時だけ見る |

- 面の共通の検査: 持ち主、世代、`state` が IDLE (lock 中は BUSY)、LOST でない、走査中の別名でない。
- **語の並び**: 記録の中の語 (埋めた頂点・色・定数・プログラム) は CPU の並び。面の中の語は LE。後端は記録の語を LE にして送り、面の中の語を CPU で送る時は LE として読んでから送る。装置が DMA で読む面には手を触れない。

- **34 の属性の形は 3 つだけ** (34 の所で見る):
  (i) 面: sid ≠ 0、stride 1〜255。
  (ii) 埋めた頂点: 全部の属性が sid = 0 で stride ≠ 0。並びは頂点の lang に依らず §3 の表と一致。`offset` は表の byte。
  (iii) 定数: sid = 0・stride = 0・F32・count 4。`offset` は**記録の末尾の埋めたデータ (`a[n]` の直後) の先頭からの byte**。4 の倍数で、64 bit で `offset + 16 ≤ 4 × inline_words`。複数の属性が同じ 4 語を指してよい。
- (i) と (iii) は同じ 34 に混ぜてよい。(ii) はほかと混ぜない (INVAL)。
- `inline_words`: (ii) は今の決まり。(iii) は上の式だけで上限なし (`max_inline_words` は見ない)。sid = 0 の属性が無ければ 0 (違えば INVAL)。
- 後端は埋めたデータを `(const u32 *)&v->a[v->n]` で読む。語は CPU の並び。
- 32: index の面は用途 BUFFER。`index_bits` は 0・16・32、`index_off` は幅の倍数、`restart` は 0・1、`first + count` は 64 bit で持つ。型の幅 (type 0〜7) は 1・2・4・2・1・2・無し・1 byte。埋めた頂点は `inline_words` が `stride / 4` の倍数で、32 の所で `(最大の番号 + 1) × stride / 4 ≤ inline_words`。
- 32 の所で確かめる関係 (INVAL): 頂点の段が lang 0 なら 34 が §3 の表と一致 (n は 4 で stride 32、5 で 40。`tex[1]` があれば 40。面の時は全部同じ sid で、offset は先頭 + 表の byte)。stride 0 の定数の属性は頂点の段が lang 1 の時だけ。結んだ texture が今の描き先の面でない。固定の fragment で段 1 があれば段 0 もある。
- lang 2 の頂点が、面に置いた 44 byte の並び ([hal-emu のオフロード設計](HAL_EMU_OFFLOAD_DESIGN.md) §8.2) でない時は、中核でなく装置の側の check が NOSYS を返す。
- 38 TARGET: 色は深度でない形式、深度は Z16・Z24S8。段 < levels、面 < 6 (CUBE。ほかは 0)、枚 < `max(d >> 段, 1)` (VOLUME。ほかは 0)。大きさは `gfx2_3d_ref_size` で比べる。色の幅は surface.c の表を `u32 gfx2_fmt_bytes(u32 fmt)` として出して引く (2 なら Z16、4 なら Z24S8)。
- 39 CLEAR: `mask` が 0・未知の bit は INVAL。
- 42: 開いている query は 1 つ (開いている間の BEGIN、開いていない id の op 1、開いている id の op 4 は INVAL)。束の終わりで開いたままなら INVAL。op 1・2・4 の id は、持ち主が呼び手か、この束の前の記録で取った物。op 5 は id を見ない。持ち主を書くのは `emit` が 0 を返した後。
- 32 の「頂点の数」は `count`。最大の番号と `caps.max_index` の比べは後端 (NOSYS。GeForce は index 無しの時だけ見る、3g §4.5)。埋めた頂点 (ii) に index を付けた 32 は、どちらの後端も NOSYS (ライブラリは先に展開する)。最大の番号は 0 から数え始める (index が全部 restart の番号でも 0)。
- 35 の `lod_min`・`lod_max` は中核は見ない。後端が使う時に面の levels で切る (写しは書き換えない)。
- 「結んだ texture が今の描き先の面でない」を見るのは 32 の所だけ (35 の所では見ない)。同じ面なら段が違っても INVAL。
- 36 の lang 0 の記録は、`gfx2_3d_apply` の後も「固定」として扱う (`program[stage]` が NULL か lang 0)。
- 39: 色の bit は色の描き先が 1 枚以上、bit 0 は深度の描き先、bit 1 は Z24S8 の深度がある時だけ。α の無い形式への 0x80 は断らない (後端が無視する)。色の bit があって色が RGBA16F・RGBA32F・R32F なら、**中核が** NOSYS を返す。
- 42 の op 4 は「持ち主が呼び手 (またはこの束で取った物) で、この束で開いていない id」。
- `gfx2_fmt_bytes` は `linear_layout` の今の式のまま。0x4b 以上と 11〜0x3f は 0。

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
- **GF が NOSYS で断る組** (ライブラリの `g3d_mipmaps` は、断られた段だけを CPU で埋める。3l §7.1 の E):
  - 拡大縮小で、元か先の段の幅か高さが 1。
  - 拡大縮小で、先が swizzle の段で、段の位置が 64 の倍数でない (幅 2 の小さい段)。
  - 等倍で、元と先が同じ面・同じ段・同じ面 (CUBE)・同じ枚 (矩形が交わらなくても)。
  - 元が swizzle で先が swizzle、矩形が段の全体でなく、先が 1 byte の形式か、先の段の位置が 64 の倍数でないか、先の段の幅か高さが 2 未満。
  - 元か先が swizzle の立体 (VOLUME) で、拡大縮小か多標本 → 1 標本。1 標本の 2D の面を挟むか、TARGET つき (線形) で作る。

### 2.4 query (42)
- 32 個の id は adapter ごとに 1 組。中核が `u32 query_owner[32]` を持ち、BEGIN・時刻の op で空きなら取る。違う持ち主なら INVAL。終了の時に中核が 0 に戻す。
- 結果は束をまたいで残る。同じ id の BEGIN で消える。`wait` = 0 で未完了なら ready = 0。`wait` = 1 は `a->fence.issued` を待ってから読む。結果の束は何も積まない。
- 条件つきの描画 (op 4) は、終わった id に限る (同じ束でもよい。装置が待つ)。束の終わりで外れる。
- 結果の束 (op 2) の答え: BEGIN の後でまだ終わり (op 1) を積んでいない id、時刻 (op 3) を取っていない id、起動してから 1 度も使っていない id は `ready` = 0。
- `wait` = 1 は、中核が fence を待った後、後端が枠を読んで未完了なら最大 100 ms 読み直す。過ぎたら `ready` = 0 (失敗にしない)。
- 隠れの数は `lo` (`hi` = 0)。時刻は装置の 64 bit の値を `hi:lo` にそのまま入れる。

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

- 記録の欄: `set` = 0 読む / 1 書く。読む時は `value` = 0、`out` = 4 byte を受ける番地。書く時は `out` = 0。違えば INVAL。束には入れない。検査の順と控えは 1 冊目 §4.1。
- 無い物は NOSYS (Rage は全部、GF も VBIOS に表が無ければ NOSYS)。1〜5・8 の head は 0。
- 書くのは画面の持ち主だけ (違えば BUSY)。ほかの持ち主が書いた値が控えに残っている間も BUSY。中核は最初の書きの前の値を控え、その持ち主の終了で書き戻す。
- 後端の口: `check` = 項目があるか・書く値が範囲と表にあるかだけを見る (レジスタを書かない)。`emit` = 書く。`readback` = 8 byte に `i32 v[2]` を入れる。`v[0]` = 今の値、`v[1]` = 書き戻す時の値。
- GF の項目ごとの読み書きは 3g §4.10。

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

**固定の fragment**: C = 頂点の色 (33 の FLAT の時は、色・鏡面・霧とも**その図形の最後の頂点**の値。帯の奇数番は (i+1, i, i+2) の順で、最後の頂点は i+2。両方の装置と CPU の道をこれに揃える)。段 0、1 の順に、texture があれば重ねる (T = texel、E = env_color、α の無い形式は T.a = 1、L8 は RGB = L)。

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

## 4. GeForce 6200 への訳

3 冊目 [GFX3D_GEFORCE.md](GFX3D_GEFORCE.md) の §4.1〜§4.14 (節の番号はそのまま)。

## 5. Rage 128 Pro への訳 (R8a〜R8d、前提は送りの口 `r128_send`)

能力: `tier3d_hw` 1、`tier3d_now` は CCE が動いている時 (`r128_send_kind()` ≥ 2) だけ 1、lang 0、`max_tex_w = h` 1024、2 枚、`max_rt` 1、`max_streams` 1、`max_samples` 1、`max_prim` 65535、`max_index` 65535、`max_inline_words` 4092、`y_bias_256` 32、`gart_bytes` は輪が動いている時だけ (R4c、それ以外は 0)。

| 段 | 束の中の訳 |
|---|---|
| R8a | `layout`: 色の描き先 = 線形 (幅は 8 画素、位置は 32 byte の倍数)、深度 = RAW。束の頭: 2D → 3D (HW2 §7.7)、初期の 15 語 (§7.2)。描き先 = DST_PITCH_OFFSET_C と DP_GUI_MASTER_CNTL_C、深度 = 1c90・1c94・1c98。scissor = 1c88・1c8c (右下は含む)。CLEAR = PAINT_MULTI (§7.6)、深度は形を偽って `Z` のタイルの bit を立てる。色の mask つきの CLEAR は DP_WRITE_MASK。束の終わり: 3D → 2D |
| R8b | 埋めた頂点 = 2500、面 (GART) の頂点 = 2300。32 B の形の bit = 1 \| 8 \| 0x40 \| 0x80、40 B は + 0x100。prim: 1→1、2→2、4→3、5→4、7→5、6→6、ほか NOSYS。y の 0.125 はライブラリが足す (`y_bias_256` = 32。M・X と同じ)。WINDOW_XY_OFFSET (1bcc) は 0 のまま |
| R8c | texture の `layout`: 2 の累乗・正方形でなくてよい・1024 まで・11 段、段は 32 byte 境界、番地の表は小さい段から (§7.4)。線形 = RAW でない。形式 1555 3、565 4、8888 6、L8 8、4444 15。端 = wrap (0〜3)。縮小 = min・mip の組 (0 最近傍、1 双線形、2〜5 mip)。env は COMBINE_CNTL_C (手本 F r128_state と M r128_texstate.c)。鍵 = 1ca4・1ca8 の比べ。書いた後は 1c9c の bit 23 |
| R8d | 比べは順が違う (深度・stencil・α の 3 つとも同じ訳): 0 0、1 1、2 3、3 2、4 5、5 6、6 4、7 7。stencil の op 0〜5 はそのまま、Z24S8 の時だけ。混ぜの係数 0〜10 はそのまま (1ca0)。α の無い描き先は先の α = 1 として 6 → 1、7・10 → 0。先の係数の 10 は、α のある描き先では NOSYS。式は 0 と 3。霧 = 1cac と鏡面の α。捨て方・平ら (最後の頂点の色。§3)・滑らか・表の向き = PM4_VC_FPU_SETUP。模様は F r128_state.c:1226 |

**Rage が NOSYS と答える物**: 36 の lang 1、37、42、35 の CUBE・VOLUME・異方性・COMPARE・SRGB・UNNORMALIZED・wrap 4〜7、段ごとに別の LOD の範囲、38 の色 2 枚目以降・多標本・深度の COPY・RAW への COPY、33 の線/点の塗り・多標本・sprite・FLAT と SPECULAR の両方・切り落としの面・点と線の太さ・ずらし・滑らかな線、40 の裏の組と範囲・op 6・7、41 の RGB と α で別の係数・式 1・2・4・係数 11〜14・logic op、index 32 bit・restart、`tiling`、6、9。さらに: 送り方が MMIO の間の全部の束、深度だけの描き先、VRAM の頂点の面 (GART か埋めた頂点だけ)、35 の `lod_min`・`lod_max` が面の段の全部でない時、2 枚の texture で `env_color` か `lod_bias` が違う時、面の `pitch` が「幅 × 画素の byte 数」でない texture、幅 8 画素未満の段・GART の元・L8 を使う COPY、38 の COPY で元と先が同じ面で交わる時。単独の記録では 4 (OVERLAY_SET。Rage は層の口が受ける)。

- 34 の定数の属性は lang 1 の時だけなので、Rage には届かない。
深度の面は RAW。texture を使う時は 1/w が要る (並びに必ず有る)。texture が 0 枚でも並びは 32 B のまま。

### 5.1 Rage の細かい決まり (R8a〜R8d)

この節の手本の略号: F = FreeBSD の DRM の r128、M = Mesa の r128 (ほかの節の M = nv30 とは別)、X = xf86-video-r128。「段 0・段 1」「結んだ段」は texture の unit、「段 l」「段の数」は mip。番地は 16 進。「type 0 (番地, n)」は `(n−1)<<16 | 番地>>2` と n 語、type 1 は `0x40000000 | (番地 2 >>2)<<11 | 番地 1 >>2` と 2 語。語は CPU の並びで組み、`r128_send` が LE にする。面の中の語 (GART の頂点・texture) は LE のまま装置が読む。

**束の流れ (`r128_3d_emit`、R8a)**

- `struct gfx2_3d_state st` を 0 から始め、`dirty = 1`。記録を `gfx2_ext_next` で順に:
  - 33〜36・38 (op 0)・40・41: `gfx2_3d_apply` → `dirty = 1`。
  - 39: `gfx2_3d_rect(x, &st, 1, &r)` が 1 なら `r128_engine_use(0)` → 消しの語。
  - 38 (op 1): 下の COPY。
  - 32: `gfx2_3d_rect(x, &st, 0, &r)` が 1 なら `r128_engine_use(2)` → 役が替わったか `dirty` なら状態の全部 (下の表の順) を積んで `dirty = 0` → `r128_3d_draw`。STIPPLE の時は、prim が三角形の系 (5・6・7) かどうかが前の 32 と変わったら積み直す。
  - 束の途中の TARGET (op 0) でも `r128_engine_use(0)` を呼ぶ。前の描き先を掃いてから、次の図形が texture として読む。
  - 終わりに `r128_engine_use(0)` (1748 = 3、1a00 = 0、16cc と 1d44 = 0xffffffff。RAGE128_DRV_DESIGN §8.9)。
- `r128_3d_check` は同じ順に `st` を進め、32・39 の前に `r128_3d_state_check`、32 の前に結んだ段ごとの `r128_3d_tex_check` と `r128_3d_draw_check`、38 (op 1) は下の COPY の検査を呼ぶ。最初に当たった番号を返す。

**状態を積む順と持ち場** (F `r128_emit_state` の順。F の 1c80 からの 12 語は、4 語と 8 語の 2 つの type 0 に分けて同じ番地へ書く)

| 順 | 語 | 書く関数 |
|---|---|---|
| 1 | type 0 (1a00, 1): `0xC701018A`、texture が 2 枚なら `\| 0x200` | `r128_3d_emit` (R8a) |
| 2 | type 0 (1c80, 4): p_o(色)、GMC_C、scissor の左上、右下 | 同 |
| 3 | type 0 (1c90, 8): 1c90、1c94、1c98、1c9c、1ca0、1ca4、1ca8、1cac | `r128_3d_state` (R8d) |
| 4 | type 1 (頭 `0x400E3EF1`): 1bc4 = `0x000F4020`、071c = FPU_SETUP | 同 |
| 5 | type 0 (1d40, 2): stencil の語、色の mask。type 0 (1bcc, 1): 0。STIPPLE なら type 0 (1480, 32): `stipple[0〜31]` | 同 |
| 6 | 段 0: type 0 (1cb0, 14) と type 0 (1d34, 2)。段 1: type 0 (1d00, 13) と type 0 (1d3c, 1) | `r128_3d_tex` (R8c)。結んだ段だけ |

**R8a**

- p_o(色) = `(段の 1 行の画素 ÷ 8)<<21 | (gpu_off + 段の位置)>>5`。GMC_C = `0x7ACC34DA` (RGB565)、`0x7ACC36DA` (XRGB8888・ARGB8888)、`0x7ACC33DA` (XRGB1555・ARGB1555)。STIPPLE で prim が三角形の系なら bit 4-7 を 9 にする (`0x…9A`、M `GL_POLYGON_STIPPLE` の枝)。
- scissor: r = `gfx2_3d_rect` の答え。1c88 = `r.y<<16 | r.x`、1c8c = `(r.y + r.h − 1)<<16 | (r.x + r.w − 1)` (M `r128UpdateClipping`)。固定の頂点は座標が画素なので、viewport は切り抜きにだけ効く。
- `r128_3d_layout`: 用途に TEXTURE があれば `r128_3d_tex_layout` の答え。TARGET の色 (RGB565・XRGB1555・ARGB1555・XRGB8888・ARGB8888、2D、1 段、1 標本): 線形、`pitch` = 幅を 8 画素に切り上げ × 画素の byte 数、`bytes = pitch × 高さ`、`align` = 32、`flags` = 0。TARGET の深度 (Z16・Z24S8): `flags = GFX2_LAYOUT_RAW`、`pitch` = 幅を 64 画素に切り上げ × 2 か 4、`bytes = pitch × (高さを 16 行に切り上げ)` (深度はタイルの並び。タイルの大きさは手本に無く、行の 64 画素は X に合わせた)、幅か高さが 2048 を超えたら NOSYS、`align` = 32。BUFFER: `bytes` = 求めた大きさ、`align` = 32。ほか (CUBE・VOLUME・多標本・`tiling`・表に無い形式) は NOSYS。`.layout` を口の表に入れるのは R8a。
- 38 (op 0) の検査: 色は 1 枚ちょうど、VRAM、`gpu_off + 段の位置` が 32 の倍数、段の 1 行の画素が 8 の倍数。深度は VRAM。
- CLEAR (F `r128_cce_dispatch_clear`、PAINT_MULTI): 色は、mask の色の bit から書き込みの mask を作る (565: R 0xF800・G 0x07E0・B 0x001F。1555: R 0x7C00・G 0x03E0・B 0x001F・A 0x8000。8888: R 0x00FF0000・G 0x0000FF00・B 0x000000FF・A 0xFF000000。α の無い形式の A は無視)。type 0 (16cc, 1) = mask → `0xC0049A00`、`0x30F030D2 | 形式<<8`、p_o(色)、色、`r.x<<16 | r.y`、`r.w<<16 | r.h` → type 0 (16cc, 1) = 0xffffffff。色は 0xAARRGGBB から詰め直す (565 = `(R>>3)<<11 | (G>>2)<<5 | B>>3`、1555 = `(A>>7)<<15 | (R>>3)<<10 | (G>>3)<<5 | B>>3`)。
- 深度の CLEAR: `0xC0049A00`、`0x70F030D2 | 形式<<8` (Z16 は 4、Z24S8 は 6)、`p_o(深度) | 0x80000000`、値、矩形 2 語。値は Z16 = `depth & 0xffff`、Z24S8 = `(depth & 0xffffff) | stencil<<24` (装置の並びは stencil が上位。公開の並びと違うが RAW なので見えない)。Z24S8 で深度と stencil の片方だけの時は GMC を `0x30F036D2` にし、前に 16cc = 0x00ffffff (深度) か 0xff000000 (stencil)、後に 0xffffffff。**片方だけの消しは手本に無い** (F はいつも両方を書く)。
- COPY (38 の op 1): 段の位置 (`gpu_off + level[l].off`)・段の pitch・段の大きさを入れた仮の `struct gfx2_surf` と `GFX2_Op` を作り、等倍は 2D の COPY (`r128_2d_check`・`r128_2d_emit`、RAGE128_DRV_DESIGN §8.5)、拡大縮小は STRETCH (`r128_scale_check`・`r128_scale_emit`、§8.9。`filter` = 1 は FILTER の旗) に渡す。そこが NOSYS なら束も NOSYS。ライブラリの `g3d_mipmaps` は、断られた段だけを CPU で埋める (GF と同じ)。

**R8b**

- 検査 (`r128_3d_draw_check`): prim は 1・2・4・5・6・7。`index_bits` は 0 か 16、`restart` = 0、最大の番号 ≤ 65535。頂点の面は GART で、輪が今の送り方 (`r128_send_kind()` = 3)。
- 形の語: 32 B = `0xC9`、40 B = `0x1C9`。種類: POINTS 1、LINES 2、LINE_STRIP 3、TRIANGLES 4、TRIFAN 5、TRISTRIP 6。
- 埋めた頂点、index 無し (X `r128_exa_render.c` の 4 頂点の扇と同じ形): `0xC0002500 | (1 + 頂点の語の数)<<16`、形、`種類 | 0x30 | count<<16`、頂点 (`first` 番目から `count` 個。記録の語をそのまま)。1 つの包みに必ず入る (4092 語まで)。
- 埋めた頂点、index あり: NOSYS (§3 の 32。ライブラリが先に展開する)。
- GART の頂点、index 無し (F `r128_cce_dispatch_vertex`): `0xC0032300`、位置、`count`、形、`種類 | 0x20 | count<<16`。
- GART の頂点、index あり (F `r128_cce_dispatch_indices`): `0xC0002300 | (3 + (count + 1) ÷ 2)<<16`、位置、0xffff、形、`種類 | 0x10 | count<<16`、続けて index を 2 つずつ `i0 | i1<<16` (奇数なら最後の上位は 0)。
- **位置の語** = `面の gpu_off + 並びの頭の offset + first × stride` (GART の頭からの byte。0x02000000 は足さない)。F は `buf->bus_address` をそのまま入れ、それを作る所は手元の手本に無い。実機で頂点が化けたら 0x02000000 を足す形に替える (1 か所)。
- 1 つの包みに入らない時 (GART の index つきだけ) の切り方。上限 V は 8184:

| prim | 1 包みの数 | 次の包みの頭に繰り返す物 |
|---|---|---|
| POINTS・LINES・TRIANGLES | V (2 と 3 の倍数) | 無し |
| LINE_STRIP | V | 前の包みの最後の 1 個 |
| TRISTRIP | V (偶数) | 前の包みの最後の 2 個 (包みごとの三角形が偶数個なので、向きと FLAT の頂点が変わらない) |
| TRIFAN | V | 最初の 1 個と、前の包みの最後の 1 個 |

- z は 0〜1 の F32 をそのまま。texture が無くても 1/w は並びに有る。s・t は割らない値 (M と同じ。1/w で装置が直す)。

**R8c**

- `r128_3d_tex_layout` (M `r128SetTexImages`): 2D、幅・高さは 2 の累乗で 1〜1024、11 段まで。ほかと SCANOUT つきは NOSYS (1 段・1 標本の 2D の形式なら、中核が今の線形の式で作る。texture としては `r128_3d_tex_check` が断る)。形式と 1cb0 の値: XRGB1555・ARGB1555 = 3、RGB565 = 4、XRGB8888・ARGB8888 = 6、L8 = 8、ARGB4444 = 15。段 l は `max(w >> l, 1) × max(h >> l, 1)`、`level[l].pitch` = 段の幅 × 画素の byte 数 (**切り上げない**。装置は 1 行 = 幅と読む)、`slice_bytes` = pitch × 段の高さ、`off` は段 0 から順に積んで段ごとに 32 に切り上げ、`bytes` = 合計、`align` = 32、`flags` = 0。
- 段 0 の 14 語 (1cb0 から):
  1. 1cb0 = `縮小<<1 | 拡大<<4 | (使う段が 1 つなら 0x80。mip = 0 も 1 段として渡す) | wrap_s<<8 | wrap_t<<11 | 形式<<16`。縮小 = `mip == 0 ? min : mip == 1 ? 2 + min : 4 + min`、拡大 = `mag` (M `r128SetTexFilter`)。
  2. 1cb4 = 混ぜの語 (下の表)。
  3. 1cb8 = `log2(幅) | log2(max(幅, 高さ))<<4 | log2(高さ)<<8 | max(log2(max(幅, 高さ)) − (段の数 − 1), 0)<<12`。段 1 があれば、段 1 の同じ 4 欄を 16 bit 上に足す。
  4. 1cbc〜1ce4 の 11 語: 番号 j (0〜10) は、段の数 > j なら段 `段の数 − 1 − j` の位置、ほかは段 0 の位置 (M `r128UploadTexImages`。番号 0 が一番小さい段)。段が 1 つなら 11 語とも段 0。位置 = `r128_card_addr(面) + level[].off`。
  - 続けて 1d34 = `0xff000000 | (env_color & 0x00ffffff)` (上位は α の無い形式の「α = 1」に使う)、1d38 = `border`。
- 段 1 の 13 語 (1d00 から): 1d00 = 同じ式に `| 1` (2 組目の s2・t2 を使う)、1d04 = 混ぜの語、1d08〜1d30 = 同じ 11 語。続けて 1d3c = `border`。
- 混ぜの語 = 入力 | 式。入力は段 0 が `0x04001000` (頂点の色と α)、段 1 が `0x08002000` (前の段)。式 (M `r128UpdateTextureEnv`、Pro の枝):

| env | α のある形式 | α の無い形式 (T.a = 1) |
|---|---|---|
| 0 掛ける | `0x0018C043` | `0x00188043` |
| 1 置き換え | `0x00180040` | 下の別扱い |
| 2 decal | `0x00188049` | `0x00188040` |
| 3 混ぜる | `0x0018C104` | `0x00188104` |
| 4 足す | `0x0018C046` | `0x00188046` |

  α の無い形式の置き換えは、α を定数 (1d34 の上位 = 0xff) から取る: 語の全体が段 0 = `0x02189040`、段 1 = `0x0218A040` (X `r128_exa_render.c` の α の無い元と同じ組。段 1 の例は無い)。「混ぜる」は M に「十分に試していない」の注がある。
- KEY: 1c9c の bit 12、1ca4 = `key` を texture の形式に詰めた値、1ca8 = 形式の RGB の bit だけ (α は比べない)。**手本に使った例が無い**。効かなければ KEY は NOSYS。
- `lod_bias` (1/256 段) は 1c9c の bit 24-31 (M `r128DDTexParameter` の表): 負 = 0x7f、0〜63 = 0x3f、64〜127 = 0、128〜255 = 0xC0、256 以上 = 0x80。近似。
- `r128_3d_caps`: 頭の能力の行の全部と、`GFX2_3D_CAP` は面が作れるかの答えのまま (INDEX8 の texture のように、面は中核の線形で作れて、束の検査が NOSYS の物がある)。

**R8d (`r128_3d_state` の語)**

- 1c90 = 深度の `gpu_off`、1c94 = `(深度の 1 行の画素 ÷ 8) | 0x10000`。深度が無ければ両方 0。
- 1c98 = `(Z24S8 なら 2) | 深度の比べ<<4 | stencil の比べ<<12 | fail<<16 | zpass<<20 | zfail<<24`。DS_TEST が無ければ深度の比べは 7、stencil の旗が無いか Z16 なら stencil の比べは 7・op は 0。
- 1c9c = `lod_bias の値<<24 | 0x00800000 | (DS_TEST なら 1) | (DS_TEST と「深度を書く」の両方なら 2) | (stencil の旗で Z24S8 なら 8) | (段 0 があれば 0x10) | (段 1 があれば 0x20) | (FOG なら 0x80) | (dither なら 0x100) | (混ぜるなら 0x200) | (α の比べなら 0x400) | (SPECULAR なら 0x800) | (KEY なら 0x1000)`。深度の面が無ければ bit 0・1・3 は 0。bit 23 (texture のキャッシュを掃く) は積むたびに立てる。TEST が無い時は bit 1 も立てない (比べない時は深度を書かない。GL と同じ決まり)。
- 1ca0 = `aref | 0x600 | (式が 3 なら 0x2000) | 元の係数<<16 | 先の係数<<20 | α の比べ<<24`。混ぜない時は元 1・先 0、α の比べが無ければ 7。係数は `src_rgb`・`dst_rgb` (α の組が違えば NOSYS)。
- 1ca4・1ca8 = KEY の値と mask (無ければ 0 と 0xffffffff)、1cac = `fog_color`。
- 071c = `0x4380 | (FRONT_CCW なら 1) | (裏を描くなら 6) | (表を描くなら 0x18) | (FLAT なら 0x20、滑らかなら 0x40)`。`cull` 1 は表を描かない、2 は裏を描かない、3 は両方描かない (M `r128UpdateCull`・`r128DDShadeModel`)。bit 14 (0x4000) が「平らな色は最後の頂点」。**表の向きの初めの値は M から導いた** (M は y を逆さにして GL の反時計回りに bit 0 = 1 を入れる。画面で反時計回りに見える三角形が表になる)。最初の三角形が出なければ bit 0 の 1 か所を入れ替える (GF の G4 と同じ扱い)。
- 1d44 (3D の描画の色の mask。16cc は全部の bit のまま) = 形式の全部の bit から、`mask_off` の bit 0〜3 (R・G・B・A) の色の bit を除いた値 (CLEAR と同じ表)。
- 1d40 = `ref | mask<<16 | wmask<<24` (M `r128DDStencilFuncSeparate`)。stencil が無ければ `0xffff0000`。
- 霧: 係数は頂点の語 (byte 20) の上位 8 bit (255 = 霧なし)。鏡面は同じ語の下位 24 bit。
- 模様 (STIPPLE): type 0 (1480, 32) に `stipple[y]` をそのまま (bit 31 が左。M は GL の上下を逆にして同じ並びにしている)。GMC_C の bit 4-7 は R8a が替える。

## 6. MPEG (6) — 1 記録 = マクロブロック 1 つ (4:2:0)

絵か場 1 枚を NV12 で渡す記録 12 (`GFX2_MpegPicture`、参照 0〜2 口) は [DVD_SHADER_DESIGN](DVD_SHADER_DESIGN.md) §5。束に 12 を 1 件だけ置き、単独の指定は INVAL、非対応の装置への `check` = 1 は `GFX2_HOW_NOSUPPORT`。

```c
typedef struct {
    GFX2_ExtHeader h;                      /* bytes = 340 + 128 × (cbp の立っている bit の数) */
    GFX2_VideoFrame dst, src[2];           /* 符号化の大きさ。使わない src は fmt = 0 */
    unsigned long mbx, mby, picture, dct, pred, stage, scale;   /* 値は今の GFX2_MPEG_* */
    unsigned long cbp;                     /* bit 5〜2 = Y0〜Y3、1 = Cb、0 = Cr */
    GFX2_MpegTap tap[2][2];                /* [区切り k][1 本目・2 本目 i]。輝度の半画素 */
    unsigned char matrix[2][64];           /* [0] 輝度 [1] 色差。LEVEL だけが使う */
    signed short coeff[6][64];             /* 立っている block だけを前から詰める。行の順 (zigzag を戻した後) */
} GFX2_MpegMacroblock;
```
欄の位置: h 0、dst 8、src 44、mbx 116、mby 120、picture 124、dct 128、pred 132、stage 136、scale 140、cbp 144、tap 148、matrix 212、coeff 340。全体 1108 byte。

- `check` の欄は無い (束の `check` を使う)。単独で渡すと INVAL (`gfx2_extended_for` は 6 を `command_bytes` の検査より前に INVAL にする。`command_bytes` の 6 の行、`GFX2_MpegBlock`、`GFX2_MPEG_COMPONENT_*`、`GFX2_MPEG_CAPS_FORMAT`・`GFX2_MPEG_CAPS_STAGE` は消す)。番号の名は `GFX2_EXT_MPEG_BLOCK` (6) のまま。
- **こまの大きさ**: `dst.w`・`dst.h` は**符号化の大きさ**で、16 の倍数。場の絵 (`picture` ≠ FRAME) は `h` が 32 の倍数 (MPEG-2 の順次走査でない列は、マクロブロックの行が偶数)。1920 × 1080 の動画は 1920 × 1088 で作る。見せる範囲は、呼び手が VIDEO_BLIT・重ね合わせの `src` で切る。端の足りないマクロブロックは無い。
- **1 回の呼び出し = 1 枚の絵**: 全部の記録で `dst`・`src[2]`・`picture` が同じ。`src[i]` は `fmt` ≠ 0 なら使う (絵の中の一部の記録だけが指してもよい)。`fmt` = 0 なら使わず、ほかの欄は見ない。
- **記録の決まり**: `cbp` は下 6 bit だけ。`pred` = INTRA は `cbp` = 0x3f だけ。`stage` = ZERO ⇔ `cbp` = 0。`cbp` の立たない block は予測だけを書く。`coeff` は bit 5 (Y0) から bit 0 (Cr) の順に、立っている block だけを 64 個ずつ詰める。`scale` と `matrix` は LEVEL だけが使い、ほかの `stage` では見ない。
- **係数の中身は見ない**: 範囲 (LEVEL は −2047〜2047、DEQUANT は −2048〜2047)、DEQUANT の和が奇数である事 (mismatch 済み)、`matrix` が 1 以上である事は呼び手が守る。外れても絵が崩れるだけ。
- **区切りの数** (`mpeg_parts`): INTRA は 0、SPLIT16X8 は 2、FRAME は 1、FIELD・DUAL_PRIME はこまの絵で 2・場の絵で 1。輝度も色差も同じ。k がこの数以上の `tap` と、INTRA の `tap` は見ない。
- **動きの単位**: 公開の `tap` は輝度の半画素。色差は `dx / 2`・`dy / 2` (C の割り算 = 0 の向き) で、`ref`・`parity` は同じ。割るのは、ライブラリが色差の `struct mpeg_tap` を作る時の 1 回だけ (`struct mpeg_tap` は成分の単位)。
- **装置で通る条件**は 3g §4.11 (NV12・VRAM・こまの絵)。ほかは NOSYS → ライブラリが SW で解く。
- **束の中の 6 (V/ext_list.c)**: `static int gfx2_ext_list_mpeg(struct list_scan *l, GFX2_ExtHeader *rec)`。`record` より前に置き、`record` の 6 の枝は `return gfx2_ext_list_mpeg(l, p);` にする。437 行のスタブと extended.h の宣言は消す。`struct list_scan` に `const GFX2_MpegMacroblock *mpeg; GFX2_VideoFrame mpeg_raw[3];` を足す (最初の記録と、そのこまの写す前の値)。長さの共通の検査は `record` が済ませている。見る順 (最初に当たった番号を返す):
  1. `h.bytes` < 340、`cbp` > 0x3f、`h.bytes` ≠ 340 + 128 × (立っている数) → INVAL。
  2. `pred` = INTRA で `cbp` ≠ 0x3f → INVAL。
  3. こま。`l->mpeg` があれば、`dst`・`src[2]` の 108 byte を `l->mpeg_raw` と `memcmp` し、違えば INVAL、同じなら `l->mpeg` のこま (sid を付け替えた後) を写す。無ければ:
     - `l->mpeg_raw` に 108 byte を控える。`dst.fmt` が 3〜5 でない、`dst.w`・`dst.h` が 0・65535 超・16 の倍数でない → INVAL。`fmt` ≠ 0 の `src[i]` の `fmt`・`w`・`h` が dst と違う → INVAL。
     - dst → src[0] → src[1] の順に、こまの中は平面 0 から、`gfx2_video_planes` の数だけ `bind_surface(l, &sid, access)` で結ぶ (dst は `GFX2_CPU_W`、src は `GFX2_CPU_R`)。失敗はその番号。続けて面の形式・幅・高さが `gfx2_video_planes` の答えと違えば INVAL、`gen` が違えば STALE。
     - `l->mpeg = rec`。
  4. `mbx >= dst.w / 16`、`mby >= dst.h / 16` → INVAL。
  ほかの欄 (`picture`・`dct`・`pred`・`stage`・`tap`・`scale`・`matrix`・係数) は中核では見ない。`tap` の `ref` は、添字に使う後端が使う分だけ見る。
- **入口 (U/mpeg_block.c)**: `int gfx2_mpeg_macroblocks(GX *g, const GFX2_MpegMacroblock *const *mb, unsigned long n)`。戻り値は、負 = 失敗、`GFX2_HOW_HW` (2) = 全部を装置で解いた、`GFX2_HOW_SW` (1) = 1 つでも SW で解いた。
  1. `gx_live`、`mb` が NULL → INVAL、adapter の gen が違えば STALE、n = 0 → `GFX2_HOW_SW`。
  2. 何も描かない内に全部を見る。`mb[0]` が NULL → INVAL、`mpeg_picture(mb[0])`、続けて全部の i で `mpeg_shape(mb[i], mb[0])`。0 でなければそこで返す。
  3. `gx_sync(g)` を 1 回。失敗はその番号。
  4. 既定は専用回路 (6) → シェーダー (12) → CPU。`gfx2_mpeg_route` の bit 0・1 で順に専用回路・シェーダーを許す (既定 3、CPU は常に可。[DVD_SHADER_DESIGN](DVD_SHADER_DESIGN.md) §6)。専用回路の束の置き場 64 KiB を、最初の呼び出しで 1 回 `malloc` してプロセスの終わりまで持つ (取れなければ NOSPC)。頭は `GFX2_ExtList` (12 byte、`check` = 0)。
  5. 記録を順に束へ写す。LEVEL は、立っている block ごとに `mpeg_iq` で直した係数を同じ詰め順で入れ、`stage` を DEQUANT にする。次の 1 つが入らないか、n 個を写し終えたら `GX_CALL(g, extended, g->a, g->ag, &list->h)`。0 なら続ける。最初の束が NOSYS か専用回路を使わない時は、NV12 の絵全体がラスタ順ならシェーダーを試せる。途中の束が NOSYS なら、**その束の最初の記録から n 個目までを全部 SW で解く** (残りは装置に聞かない)。ほかの番号はそこで返す (前の束までは描いてある)。全部 0 なら `GFX2_HOW_HW`。
  6. SW は、束の写しでなく呼び手の記録から解く。(a) `describe` を 1 回 (dst と、`fmt` ≠ 0 の src の全平面)。面を引けなければその番号、`gen` 違いは STALE、形が `gfx2_video_planes` の答えと違えば INVAL、走査の面 (`GFX2_USE_SCANOUT`) は NOSYS。(b) 全平面を dst → src[0] → src[1] の順に 1 回 lock する (dst は flags 0、src は `GFX2_LOCK_READONLY`、同じ sid は先に取った物を使う)。失敗は、取った分を逆順に返してその番号。(c) 記録ごとに Y・Cb・Cr の `struct mpeg_plan` を作り、block を `restore` で書く。(d) 逆順に unlock して `GFX2_HOW_SW`。
  7. SYSMEM でなければ使えない、という今の条件は外す (VRAM のこまも lock で解く)。
- **内部の型と関数 (U/mpeg_int.h、公開しない)**: `Block` の typedef と `struct mpeg_shape` は消す。
  - `static inline u32 mpeg_parts(const GFX2_MpegMacroblock *mb)`: 上の「区切りの数」。
  - `int mpeg_picture(const GFX2_MpegMacroblock *mb)` (mpeg_shape.c、絵に 1 回)。順: `valid_frame(dst)` → INVAL。`dst.fmt` ≤ 2 → NOSYS。`w`・`h` が 16 の倍数でない、`picture` > 2、`picture` ≠ FRAME で `h` が 32 の倍数でない → INVAL。`fmt` ≠ 0 の `src[i]` ごとに、`fmt`・`w`・`h` が dst と違う、`valid_frame` でない、dst と面を共有する (今の `valid_overlap` の `shared`) のに 36 byte が全部同じでないか `picture` = FRAME → INVAL。
  - `int mpeg_shape(const GFX2_MpegMacroblock *mb, const GFX2_MpegMacroblock *first)` (mpeg_shape.c、記録ごと。0 か INVAL)。順: `mb` が NULL。`h.code` ≠ 6。`h.bytes` < 340 (ここまで `cbp` を読まない)。`cbp` > 0x3f。長さの式。`dst`・`src`・`picture` が `first` と違う。`mbx >= w / 16`、`mby >= h / 16` (場の絵は `h / 32`)。`dct` > 1、`picture` ≠ FRAME で `dct` = 0、`pred` > 4、`stage` > 2、FRAME 予測で場の絵、SPLIT16X8 でこまの絵、INTRA で `cbp` ≠ 0x3f、`stage` = ZERO と `cbp` = 0 の片方だけ。LEVEL の `scale` が今の表の値でない。`tap` は k < `mpeg_parts(mb)` だけを見る: `ref` = 0 は i = 0 か DUAL_PRIME なら INVAL、ほかは飛ばす。`ref` > 2、`parity` > 1、`src[ref − 1].fmt` = 0、FRAME 予測で `parity` ≠ 0。own = 場の絵なら `picture − 1`、こまの絵なら k として、DUAL_PRIME で `parity` ≠ own ^ i、指すこまが dst と同じ (平面 0 の sid が同じ) で `parity` = own → INVAL。
  - `void mpeg_iq(const GFX2_MpegMacroblock *mb, unsigned b, const short *level, short out[64])`: `b` は元の block の番号 0〜5、`level` は詰めた係数のその block の 64 個、`matrix` = `mb->matrix[b >= 4]`。式は今のまま。立っている block だけで呼ぶ。
  - `struct mpeg_plan` は成分 1 つの分。`cmd` の型を `const GFX2_MpegMacroblock *` に替え、名と、ほかの欄 (`dst`・`part[2]`・`rows`) と `struct mpeg_view`・`mpeg_tap`・`mpeg_part` は今のまま。`rows` は輝度 16・色差 8。`part[k]` は k < `mpeg_parts` だけを埋める。`mpeg_predict`・`mpeg_idct` の中身は変えない。
  - `static void restore(const struct mpeg_plan *plan, u32 b, const short *coeff)` (mpeg_block.c)。`coeff` は立っていない block なら NULL (残差 0)。LEVEL は `mpeg_iq` → `mpeg_idct`、DEQUANT は `mpeg_idct`。x0 = b < 4 なら `mbx × 16 + (b & 1) × 8`、ほかは `mbx × 8`。y0 = `rows × mby`、行 j (0〜7) の y = y0 + (b < 4 ? (b / 2) × 8 : 0) + j。場の絵は `2 × y + picture − 1`、こまの絵の輝度で `dct` = FIELD は `y0 + 2 × j + b / 2`。端の検査は要らない。
  - 平面の選び: I420 は Cb = p[1]・Cr = p[2]、YV12 はその逆、NV12 は両方 p[1] で `step` = 2、`byte` は Cb 0・Cr 1。
- **こまの面**: `int gfx2_video_create(unsigned long a, unsigned long ag, unsigned long fmt, unsigned long w, unsigned long h, unsigned long pool, GFX2_VideoAllocation *out)`。`pool` は `GFX2_POOL_SYSMEM` (用途 `GFX2_USE_STAGING`、今のまま) か `GFX2_POOL_VRAM` (用途 `GFX2_USE_TEXTURE`)。ほかは INVAL (今の引数の検査と同じ所で見る)。大きさは丸めない。MPEG に使うこまは、呼び手が符号化の大きさで作る。`video_plan_input` の大きさの検査は今のまま (等しい)。pool を選ぶのは呼び手で、`gfx2_ext_caps(a, ag, GFX2_EXT_MPEG_BLOCK, &c)` の `c.now_hw` が 1 なら VRAM、0 なら SYSMEM。場の絵が多い流れは SYSMEM を選んでよい (VRAM のこまを SW で解くと読みが遅い)。
- **能力**: `gfx2_ext_caps(GFX2_EXT_MPEG_BLOCK)` は `now_sw = exact = 1`。`hw = now_hw` は、仮の束 (64×64 の NV12・VRAM の仮の面 2 枚 (`gfx2_probe_surf`、1 冊目 §4.1) を dst、`pred` = INTRA、`stage` = DEQUANT、`cbp` = 0x3f、係数は 0 番だけ 1) か、仮の記録 12 (64×64、`refs` = 0) のどちらかを `a->be->check` が受け、かつ `arch_cpu_3d_ok()` と `caps.tier3d_now` ≠ 0 の時だけ 1。記録 12 だけの能力値は無い。
- **ABI と写し**: 公開の型の大きさと `gfx2_video_create` の引数が変わるので ABI の世代を 1 つ上げる。Rust の写し (sdk/rust/os32api/src/gfx2_mpeg.rs と gfx2_video.rs) を同じ形に直す。`gfx2_chk_*` の typedef を `GFX2_MpegMacroblock` に 1 行 (1108 byte)。
- **`gfxdiag mpeg`** (gfxdiag_mpeg.h。下の表の 13 場面。ほかに NV12 の全画面の 11 場面。`gfxdiag mpeg time` は道別の復元時間、DVD_SHADER_DESIGN §7): 表の 1 場面 = 1 マクロブロック = `gfx2_mpeg_macroblocks` を 1 回 (n = 1)。`check` = 1 の問い合わせは消す。こまは `gfx2_ext_caps(6)` の答えで pool を選ぶ。PASS の行の終わりに、戻り値が `GFX2_HOW_HW` なら ` mpeg=hw` (shader 指定時は ` mpeg=shader`)、`GFX2_HOW_SW` なら ` mpeg=sw` を付ける (戻り値が負で正しい 2 場面と、FAIL の行には付けない)。変える場面の大きさ: dual-prime 16×32、cb-* の 3 つは 32×32。ほかは今のまま。INTRA の場面 (level-dc・cb-*・yuv422) は `cbp` = 0x3f、6 block とも DC = 1024、`scale` = 2、`matrix` は 2 つとも全部 16。表に無い画素は元の値のまま (初期値と参照の値は今の `mpeg_byte` のまま。参照の色差は 0xa5 なので、inter の場面の色差は 0xa5)。

| 場面 | cbp と入力 | 戻り | 期待 |
|---|---|---|---|
| level-dc | 0x3f | HOW | 全平面の画素が 128 |
| dequant-inter | NV12。0x30、[0][0] = 9、[1][0] = −9 | HOW | Y の行 0〜7 は x 0〜7 が 101・x 8〜15 が 99、行 8〜15 は 100 |
| dequant-even | 0x20、[0][0] = 8 | HOW | Y の左上 8×8 が 101、ほかの Y は 100 (和が偶数でも断らない) |
| signed-ac | NV12。0x20、[0][1] = −65 | HOW | Y の左上 8×8 の各行が 89,90,94,98,102,106,110,111、ほかの Y は 100 |
| half-pel | 0 | HOW | Y の 16×16 が全部 1 |
| field-split | 0、`tap[0][0]` = {1,1,0,0}、`tap[1][0]` = {1,0,4,0} | HOW | Cb の偶数行 r は、r < 8 が (r + 1) × 8 + x、r ≥ 8 が r × 8 + min(x + 1, 7)。奇数行・Y・Cr は 0xa5 |
| dual-prime | 0 | HOW | Y の奇数行 r (0〜31) の x 0〜15 が 50 + r / 2、偶数行は元の 60 + r |
| cb-i420・cb-yv12 | 0x3f、`mbx` = `mby` = 1 | HOW | Y の x・r とも 16〜31、p[1]・p[2] の x・r とも 8〜15 が 128 |
| cb-nv12 | 同じ | HOW | Y の x・r とも 16〜31、p[1] の行 8〜15 の byte 16〜31 が 128 |
| yuv422 | 0x3f | NOSYS | 変化なし |
| empty | 0、1×1、参照なし | INVAL | 変化なし (16 の倍数でない大きさを断る) |
| wide32 | 0、`mbx` = 1、`dx` = 2 | HOW | Y の全 16 行で x = 16 が 83、x 17〜31 が 7 |

- **確かめていない** (C5b): VRAM のこま (`GFX2_USE_TEXTURE` だけの面) が、ライブラリの lock と READBACK の両方で通るか。通らなければ用途に `GFX2_USE_RENDER2D` を足す。

**GF の実行** (G10a・G10b) は 3g §4.11。

## 7. ライブラリ libos32g3d

4 冊目 [GFX3D_LIB.md](GFX3D_LIB.md) の §7.1〜§7.6 (節の番号はそのまま)。
