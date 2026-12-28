#ifndef OS32_GFX2_3D_H
#define OS32_GFX2_3D_H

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
    unsigned long stipple[32]; /* 上から 32 行、bit 31 が左端 */ } GFX2_3dRaster;                                                                                  /* 33 */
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
typedef char gfx2_chk_SurfaceSpec[sizeof(unsigned long) != 4 || sizeof(GFX2_SurfaceSpec) == 20 ? 1 : -1];
typedef char gfx2_chk_SurfaceLevel[sizeof(unsigned long) != 4 || sizeof(GFX2_SurfaceLevel) == 12 ? 1 : -1];
typedef char gfx2_chk_SurfaceLayout[sizeof(unsigned long) != 4 || sizeof(GFX2_SurfaceLayout) == 172 ? 1 : -1];
typedef char gfx2_chk_ExtList[sizeof(unsigned long) != 4 || sizeof(GFX2_ExtList) == 12 ? 1 : -1];
typedef char gfx2_chk_3dRef[sizeof(unsigned long) != 4 || sizeof(GFX2_3dRef) == 16 ? 1 : -1];
typedef char gfx2_chk_3dDraw[sizeof(unsigned long) != 4 || sizeof(GFX2_3dDraw) == 40 ? 1 : -1];
typedef char gfx2_chk_3dRaster[sizeof(unsigned long) != 4 || sizeof(GFX2_3dRaster) == 256 ? 1 : -1];
typedef char gfx2_chk_3dAttr[sizeof(unsigned long) != 4 || sizeof(GFX2_3dAttr) == 24 ? 1 : -1];
typedef char gfx2_chk_3dVertex[sizeof(unsigned long) != 4 || sizeof(GFX2_3dVertex) == 40 ? 1 : -1];
typedef char gfx2_chk_3dTexture[sizeof(unsigned long) != 4 || sizeof(GFX2_3dTexture) == 80 ? 1 : -1];
typedef char gfx2_chk_3dProgram[sizeof(unsigned long) != 4 || sizeof(GFX2_3dProgram) == 44 ? 1 : -1];
typedef char gfx2_chk_3dConstant[sizeof(unsigned long) != 4 || sizeof(GFX2_3dConstant) == 32 ? 1 : -1];
typedef char gfx2_chk_3dTarget[sizeof(unsigned long) != 4 || sizeof(GFX2_3dTarget) == 96 ? 1 : -1];
typedef char gfx2_chk_3dCopy[sizeof(unsigned long) != 4 || sizeof(GFX2_3dCopy) == 80 ? 1 : -1];
typedef char gfx2_chk_3dClear[sizeof(unsigned long) != 4 || sizeof(GFX2_3dClear) == 24 ? 1 : -1];
typedef char gfx2_chk_3dStencil[sizeof(unsigned long) != 4 || sizeof(GFX2_3dStencil) == 28 ? 1 : -1];
typedef char gfx2_chk_3dDepthStencil[sizeof(unsigned long) != 4 || sizeof(GFX2_3dDepthStencil) == 80 ? 1 : -1];
typedef char gfx2_chk_3dBlend[sizeof(unsigned long) != 4 || sizeof(GFX2_3dBlend) == 56 ? 1 : -1];
typedef char gfx2_chk_3dQuery[sizeof(unsigned long) != 4 || sizeof(GFX2_3dQuery) == 24 ? 1 : -1];
typedef char gfx2_chk_3dResult[sizeof(unsigned long) != 4 || sizeof(GFX2_3dResult) == 12 ? 1 : -1];
typedef char gfx2_chk_Prop[sizeof(unsigned long) != 4 || sizeof(GFX2_Prop) == 28 ? 1 : -1];

#endif
