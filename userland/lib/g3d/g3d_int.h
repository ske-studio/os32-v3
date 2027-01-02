#ifndef G3D_INT_H
#define G3D_INT_H
#include "os32api.h"
#include "os32_g3d.h"
#include "os32_g3d_table.h"

static inline unsigned short g3d_le16(unsigned short v)
{
    return __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ ? v : __builtin_bswap16(v);
}

static inline u32 g3d_le32(u32 v)
{
    return __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ ? v : __builtin_bswap32(v);
}

static inline u32 g3d_expand5(u32 v)
{
    v &= 31;
    return (v << 3) | (v >> 2);
}

/* 帯は奇数番だけ最初の 2 点を交換し、末尾は FLAT 用に保つ。 */
static inline u32 g3d_size(u32 prim)
{
    return prim == 1 ? 1 : prim <= 4 ? 2 : 3;
}

static inline void g3d_primitive(u32 prim, const unsigned short *index, u32 i, u32 at[3])
{
    u32 size = g3d_size(prim);
    for (u32 j = 0; j < size; ++j) {
        u32 pos = i + j;
        if (prim == GFX2_PRIM_TRIFAN && !j) pos = 0;
        if (prim == GFX2_PRIM_TRISTRIP && (i & 1) && j < 2) pos = i + 1 - j;
        at[j] = index ? index[pos] : pos;
    }
}

extern KernelAPI *kapi;
typedef struct {
    int (*ident)(GX *, GXSurface *, unsigned long *a, unsigned long *ag, unsigned long *sid, unsigned long *sgen);
    int (*screen)(GX *, GXSurface **);
    int (*screen_info)(GX *, int *w, int *h, unsigned long *colors);
    int (*create)(GX *, int w, int h, unsigned long fmt, unsigned long usage, GXSurface **);
    int (*free)(GXSurface *);
    int (*copy)(GXSurface *, GXRect, GXSurface *, GXRect, const GXColor *);
    int (*present)(GX *, const GXRect *);
    int (*flush)(GX *);
} G3D_Host;   /* 順に gfx2_draw_ident・screen・screen_info・create・free・copy・present・flush */
struct g3d_span {                 /* 1 行の続いた画素。L3a が埋めて L3b・L3c に渡す */
    int y, x0, n;                 /* 行、左端の画素、数 (1〜w) */
    float w0, dw;                 /* 1/w: 左端の画素の中心での値と、右へ 1 画素の差 */
    float st[2][2], dst[2][2];    /* [unit][0 = s/w、1 = t/w]: 同じ */
    int lod[2];                   /* 1/256 段。三角形ごとに g3d_sw_lod の値。線・点は 0 */
};
struct g3d_sw {
    unsigned char *color; unsigned long pitch;   /* lock 中の色の面。NULL = lock していない */
    void *depth;                                 /* Z16: unsigned short、Z24S8: unsigned long (深度 << 8 | stencil)。w × h 個 */
    int rx0, ry0, rx1, ry1;                      /* 描く範囲。右と下は含まない */
    unsigned long *col, *spc, *tex[2];           /* 各 w 個。col = 0xAARRGGBB、spc = 霧 << 24 | 鏡面、tex = texel */
    unsigned char *kill;                         /* w 個。0 以外 = 書かない */
    unsigned long need;                          /* bit 0・1 = texture 0・1、bit 2 = g3d_sw_combine_span、bit 3 = g3d_sw_blend_span */
};
struct g3d_obj {                         /* 番号 1〜64 の物。kind 0 = 空き */
    unsigned long kind;                  /* 1 = 面 (texture・描き先)、2 = プログラム */
    GFX2_SurfaceSpec spec;
    unsigned long sid;                   /* 装置の道の面、fragment のプログラムの BUFFER。ほかは 0 */
    GFX2_SurfaceLayout layout;
    unsigned long *level[11];            /* CPU の道: 段ごとの画素 0xAARRGGBB (CPU の並び)。mem_alloc */
    GFX2_3dProgram head;                 /* プログラム: g3d_asm の出力の写し */
    unsigned long *code;                 /* 語の写し (CPU の並び)。mem_alloc */
    G3D_AsmConst *consts; unsigned long nconst;   /* mem_alloc */
    unsigned long slot, slot_bytes, used;         /* fragment: 今の枠、1 枠の byte、今の枠を束が指したか */
    unsigned char *va;                            /* fragment の面を lock 中の番地。0 = lock していない */
};
struct G3D {
    const G3D_Host *host; GX *gx;
    unsigned long a, ag, route, w, h, fmt, zfmt, screen_fmt;
    GFX2_Caps caps;
    GXSurface *present, *mid;  unsigned long present_sid, mid_sid;  /* GART の時は mid_sid だけ */
    GXSurface *line;  unsigned long line_sid;                 /* T を行の並びに直す VRAM の面。GART の M と一緒の時だけ */
    unsigned long index_hw; /* T から P へ 2D で INDEX8 に変換 */
    unsigned long color_sid, depth_sid;                       /* 装置の道の T・Z */
    GFX2_3dRaster rs; GFX2_3dDepthStencil ds; GFX2_3dBlend bl; GFX2_3dTarget tg;   /* 影。sid の欄はライブラリの番号 */
    GFX2_3dTexture tx[16];  unsigned long prog[2];            /* prog[段] = プログラムの番号。0 = 固定 */
    GFX2_F32 vpc[468][4];   unsigned long vpc_n;              /* 37 の影と、書いた番号の最大 + 1 */
    unsigned char *list;    unsigned long used, open;         /* 束 (65536 B)。used は頭を含む byte */
    unsigned long vb_sid[4], vb_n, vb, vpos, vb_locked, vb_used;    /* 頂点の面。vb_used は開いている束が指す面の bit */
    unsigned char *vb_va;
    struct g3d_obj obj[G3D_MAX_OBJECTS];
    G3D_Mat mv, proj, mvp;  G3D_Light light[G3D_MAX_LIGHTS];  unsigned long nlight;  G3D_Material mat;   /* L2 */
    unsigned long tl_on, tl_dirty;
    void *tl;               unsigned long tl_cap;                                                         /* L2 の作業域 */
    struct g3d_sw sw;                                         /* L3a〜c (§7.2) */
    unsigned long colors, pal[256]; unsigned char *lut, *lut_ok;      /* INDEX8 の画面: 色表の写しと 65536 個の表 */
};

int g3d_e_init(KernelAPI *api);
int g3d_e_open(const G3D_Host *host, GX *g, int w, int h, unsigned long want, G3D **out);
int g3d_e_close(G3D *d);
int g3d_e_info(G3D *d, unsigned long *route, GFX2_Caps *caps);
int g3d_e_state(G3D *d, const GFX2_ExtHeader *record);
int g3d_e_texture(G3D *d, const GFX2_SurfaceSpec *spec, unsigned long *id);
int g3d_e_upload(G3D *d, unsigned long id, unsigned long level, unsigned long face, unsigned long slice,
               const void *pixels, unsigned long pitch);
int g3d_e_mipmaps(G3D *d, unsigned long id);
int g3d_e_program(G3D *d, const GFX2_3dProgram *head, const unsigned long *code,
                const G3D_AsmConst *consts, unsigned long nconst, unsigned long *id);
int g3d_e_free(G3D *d, unsigned long id);
int g3d_e_clear(G3D *d, unsigned long mask, unsigned long argb, float depth, unsigned long stencil);
int g3d_e_draw_tlv(G3D *d, unsigned long prim, const G3D_TLV *v, unsigned long n,
                 const unsigned short *index, unsigned long ni);
int g3d_e_draw_model(G3D *d, u32 prim, const G3D_Vertex *v, u32 n,
                     const unsigned short *index, u32 count);
int g3d_e_draw(G3D *d, unsigned long prim, const G3D_Vertex *v, unsigned long n,
             const unsigned short *index, unsigned long ni);
#define G3D_VS_BYTES 3384u
void g3d_viewport(const G3D *d, float v[4]);
void g3d_vs_raster(const G3D *d, GFX2_3dRaster *r);
u32 g3d_vs_emit(G3D *d, void *dst);

int g3d_e_matrix(G3D *d, unsigned long which, const G3D_Mat *m);
int g3d_e_lights(G3D *d, const G3D_Light *l, unsigned long n, const G3D_Material *m);
int g3d_e_flush(G3D *d);
int g3d_e_frame(G3D *d, unsigned long *sid);
int g3d_e_present(G3D *d, int x, int y);
int g3d_e_read(G3D *d, int x, int y, int w, int h, unsigned long *argb);
int g3d_e_asm(unsigned long stage, const char *text, GFX2_3dProgram *head, unsigned long *code,
            unsigned long max_words, G3D_AsmConst *consts, unsigned long *nconst);
int g3d_e_fp_constant(G3D *d, unsigned long id, const char *name, const float v[4]);
int g3d_sw_clear(G3D *, unsigned long mask, unsigned long argb, unsigned long depth, unsigned long stencil);
int g3d_sw_draw(G3D *, unsigned long prim, const G3D_TLV *v, unsigned long n, const unsigned short *index, unsigned long ni);
int g3d_sw_texture(G3D *, unsigned long unit);
int g3d_sw_mipmaps(G3D *, unsigned long id);
int g3d_sw_combine(G3D *);
struct g3d_asm_src { unsigned long kind /* 0 無し 1 r 2 入力 3 定数 4 texture の unit 5 飛び先 */, index,
    swz /* 2 bit × 4。x が下 */, neg, abs; float imm[4]; const char *symbol; int name /* 名前つき定数の番号。直の定数と頂点は −1 */; };
struct g3d_asm_insn { char op[8]; unsigned long sat, cc_update, cond /* 無ければ 7 */, cond_swz,
    dst_kind /* 0 無し 1 r 2 出力 */, dst_index, mask /* bit 0 = x */, nsrc, line; struct g3d_asm_src src[3]; };
int g3d_asm_parse(const char *text, u32 stage,
                  int (*emit)(void *, const struct g3d_asm_insn *), void *ctx, u32 *line);
int g3d_asm_vp(const char *text, GFX2_3dProgram *head, unsigned long *code, unsigned long max_words);
int g3d_asm_fp(const char *text, GFX2_3dProgram *head, unsigned long *code, unsigned long max_words, G3D_AsmConst *consts, unsigned long *nconst);
void g3d_sw_upload(G3D *, struct g3d_obj *, unsigned long level, const void *pixels, unsigned long pitch);
int g3d_sw_lod(G3D *, unsigned long unit, const G3D_TLV *a, const G3D_TLV *b, const G3D_TLV *c);
void g3d_sw_tex_span(G3D *, unsigned long unit, const struct g3d_span *, unsigned long *out);
void g3d_sw_combine_span(G3D *, const struct g3d_span *);
void g3d_sw_blend_span(G3D *, const struct g3d_span *);
#endif
