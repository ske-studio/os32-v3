#ifndef OS32_G3D_H
#define OS32_G3D_H
/* libos32g3d: 3D の描画。C89。アプリは libos32g3d.a と libos32gfx2.a を結ぶ。
 * 実体は /sys/lib/libos32g3d.shlib (exec の時にカーネルが載せる)。 */
#include "os32_gfx2_draw.h"
#include "os32_gfx2_3d.h"

typedef struct G3D G3D;
typedef struct { float x, y, z, rhw; unsigned long color, spec; float s, t, s2, t2; } G3D_TLV;     /* 40 B。CPU の並び */
typedef struct { float x, y, z, nx, ny, nz; unsigned long color; float s, t, s2, t2; } G3D_Vertex; /* 44 B */
typedef struct { float m[4][4]; } G3D_Mat;      /* m[行][列]。列ベクトル: v' = M v */
typedef struct { unsigned long kind /* 0 平行 1 点 */; float pos[3], color[3], ambient[3], range; } G3D_Light;
typedef struct { float ambient[4], diffuse[4], specular[4], power; } G3D_Material;
typedef struct { char name[16]; unsigned long word; } G3D_AsmConst;   /* word = プログラムの頭からの語の番号 */
typedef char g3d_chk_TLV[sizeof(unsigned long) != 4 || sizeof(G3D_TLV) == 40 ? 1 : -1];
typedef char g3d_chk_Vertex[sizeof(unsigned long) != 4 || sizeof(G3D_Vertex) == 44 ? 1 : -1];

#define G3D_ROUTE_CPU 0
#define G3D_ROUTE_FIXED 1
#define G3D_ROUTE_PROGRAM 2
#define G3D_ROUTE_AUTO 3                /* g3d_open の want だけ。装置があれば FIXED、無ければ CPU */
#define G3D_TARGET_COLOR 0x10000ul      /* 38 の sid に書く: g3d_open の色の面 */
#define G3D_TARGET_DEPTH 0x10001ul      /* 38 の sid に書く: g3d_open の深度の面 */
#define G3D_MAX_OBJECTS 64              /* texture とプログラムを合わせた数。番号は 1〜64 */
#define G3D_MAX_LIGHTS 8

int g3d_open(GX *g, int w, int h, unsigned long want, G3D **out);
int g3d_close(G3D *d);                                   /* gfx2_draw_close(g) より前に呼ぶ */
int g3d_info(G3D *d, unsigned long *route, GFX2_Caps *caps);
int g3d_state(G3D *d, const GFX2_ExtHeader *record);     /* 33・35・36・37・38 (op 0)・40・41 */
int g3d_texture(G3D *d, const GFX2_SurfaceSpec *spec, unsigned long *id);
int g3d_upload(G3D *d, unsigned long id, unsigned long level, unsigned long face, unsigned long slice,
               const void *pixels, unsigned long pitch);
int g3d_mipmaps(G3D *d, unsigned long id);
int g3d_program(G3D *d, const GFX2_3dProgram *head, const unsigned long *code,
                const G3D_AsmConst *consts, unsigned long nconst, unsigned long *id);
int g3d_free(G3D *d, unsigned long id);
int g3d_clear(G3D *d, unsigned long mask, unsigned long argb, float depth, unsigned long stencil);
int g3d_draw_tlv(G3D *d, unsigned long prim, const G3D_TLV *v, unsigned long n,
                 const unsigned short *index, unsigned long ni);
int g3d_draw(G3D *d, unsigned long prim, const G3D_Vertex *v, unsigned long n,
             const unsigned short *index, unsigned long ni);
int g3d_matrix(G3D *d, unsigned long which /* 0 model-view 1 投影 */, const G3D_Mat *m);
int g3d_lights(G3D *d, const G3D_Light *l, unsigned long n, const G3D_Material *m);
int g3d_flush(G3D *d);
int g3d_frame(G3D *d, unsigned long *sid);               /* 描き終えた 1 枚 (画面と同じ形式・線形) の面の sid */
int g3d_present(G3D *d, int x, int y);                   /* GX の画面へ出す。待たない。画面の書き換えに合わせたいアプリは g3d_flush → gfx2_draw_vblank → g3d_present */
int g3d_read(G3D *d, int x, int y, int w, int h, unsigned long *argb);   /* 色を 0xAARRGGBB (CPU の並び) で読む */
int g3d_asm(unsigned long stage, const char *text, GFX2_3dProgram *head, unsigned long *code,
            unsigned long max_words, G3D_AsmConst *consts, unsigned long *nconst);
int g3d_fp_constant(G3D *d, unsigned long id, const char *name, const float v[4]);
#endif
