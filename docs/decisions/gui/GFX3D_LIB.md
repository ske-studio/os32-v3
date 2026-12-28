# ライブラリ libos32g3d と、見本・診断・全画面の口 (4 冊目)

> 状態: **実装済み** (2026-12-28、L1〜L6)。本文の「スタブ」「後の段」は書いた時の順を示す記録。1 冊目は [GFX3D_DESIGN.md](GFX3D_DESIGN.md)、記録の意味は [GFX3D_RECORDS.md](GFX3D_RECORDS.md) (以下「3d」)、GeForce への訳は GFX3D_GEFORCE.md (以下「3g」)。
節の番号は 2〜4 冊目で通し (この冊は §7。GeForce への訳は [GFX3D_GEFORCE.md](GFX3D_GEFORCE.md) の §4)。CPU で描く道はエミュレータで動いた (`g3ddemo`)。カードの道は Ra266 の 6200 (2026-12-28) で `g3ddemo` と `gfxdiag 3d` が動いた。ほかは実機で未確認 (§7.6)。
略号: L/ = userland/lib/g3d、U/ = userland/lib/gfx/v2、M = Mesa nv30 (MIT、手本)、P・T・Z・M の面の名は §7.1 の B。

## 7. ライブラリ libos32g3d (L1〜L6)

### 7.1 公開の口 (sdk/include/os32/os32_g3d.h の全文。段 L1 が置く)

```c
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
int g3d_present(G3D *d, int x, int y);                   /* g3d_open に渡した GX の画面へ出す */
int g3d_read(G3D *d, int x, int y, int w, int h, unsigned long *argb);   /* 色を 0xAARRGGBB (CPU の並び) で読む */
int g3d_asm(unsigned long stage, const char *text, GFX2_3dProgram *head, unsigned long *code,
            unsigned long max_words, G3D_AsmConst *consts, unsigned long *nconst);
int g3d_fp_constant(G3D *d, unsigned long id, const char *name, const float v[4]);
#endif
```

公開は 20 本。

#### A. 作り (L1)

- **GX を触るのはアプリの側だけ。** .shlib は KAPI と、`g3d_open` の時に stub が渡す「アプリの libos32gfx2 の関数の表」(`G3D_Host`) だけを使う。.shlib に libos32gfx2 を結ばない。gx_internal.h を読まない。面や GX をアプリと .shlib の間で確保・解放し合わない (確保した側が解放する)。
- 置くファイル:

| ファイル | 中身 |
|---|---|
| sdk/include/os32/os32_g3d.h | 上の全文 |
| sdk/include/os32/os32_g3d_table.h | 口の表の並びと版 (下)。stub と .shlib の両方が読む、並びの 1 か所 |
| sdk/g3d/stub.c | アプリに結ぶ stub。`libos32g3d.a` になる (build/libs.mk に `$(eval $(call DEFINE_LIB,libos32g3d,sdk/g3d,-ffunction-sections,))` の 1 行) |
| L/g3d_int.h | `struct G3D`・`G3D_Host`・中の関数の宣言 |
| L/g3d_table.c | `.shlib_hdr` の頭と口の表、世代と KAPI の並びの印、`g3d_shlib_init` |
| L/g3d_list.c | 84〜95 と `g3d_frame`・`g3d_read`・`g3d_program` (L1) |
| L/g3d_tl.c・g3d_sw.c・g3d_sw_tex.c・g3d_sw_env.c・g3d_asm.c・g3d_asm_fp.c | [GFX3D_STUBS](GFX3D_STUBS.md) 96〜107 のとおり。L1 が NOSYS のスタブで置く |

- os32_g3d_table.h:
```c
#define G3D_SHLIB_VERSION 1
#define G3D_ENTRIES(X) X(init) X(open) X(close) X(info) X(state) X(texture) X(upload) X(mipmaps) X(program) \
    X(free) X(clear) X(draw_tlv) X(draw) X(matrix) X(lights) X(flush) X(frame) X(present) X(read) X(asm) X(fp_constant)
enum {
#define X(n) G3D_E_##n,
    G3D_ENTRIES(X)
#undef X
    G3D_NFUNC                                   /* 21 */
};
```
  口を足す時は `G3D_ENTRIES` の末尾に足し、`G3D_SHLIB_VERSION` を上げる。
- L/g3d_table.c (両機種で同じソース。snd の header.asm・header_ppc.S に当たる物を C で書く):
```c
extern char __shlib_data_start[], __shlib_data_pages[], __shlib_text_pages[];
#define X(n) (void *)g3d_e_##n,
const struct { unsigned long magic, version, nfunc; void *data, *dpages, *tpages; unsigned long protocol, zero;
               void *entry[G3D_NFUNC]; } __os32_shlib_header __attribute__((section(".shlib_hdr"), used)) =
    { 0x42494C53ul, G3D_SHLIB_VERSION, G3D_NFUNC, __shlib_data_start, __shlib_data_pages, __shlib_text_pages,
      OS32_SHLIB_PROTOCOL, 0, { G3D_ENTRIES(X) } };
#undef X
OS32_KAPI_LAYOUT_STAMP();
unsigned long g3d_data_anchor = 1;              /* 生の像を data の頭まで届かせる (mkshlib の「invalid shlib code range」) */
```
  `.os32_generations` の 4 語は、snd の header-stamped.S が置く物と同じ値を C の配列で置く。そのためのマクロ `OS32_GENERATIONS_STAMP()` を sdk/include/os32/os32_generations.h に足す (L1)。
- 口の関数は `g3d_e_<名>`。`g3d_e_init(KernelAPI *api)` は api を .shlib の中の `kapi` に控えて 0 を返す。`g3d_e_open(const G3D_Host *host, GX *g, int w, int h, unsigned long want, G3D **out)` だけ引数が公開の口と違う。ほかは公開の口と同じ引数。
- `G3D_Host` (L/g3d_int.h。stub が static const で持ち、アプリの関数の番地を入れる):
```c
typedef struct {
    int (*ident)(GX *, GXSurface *, unsigned long *a, unsigned long *ag, unsigned long *sid, unsigned long *sgen);
    int (*screen)(GX *, GXSurface **);
    int (*screen_info)(GX *, int *w, int *h, unsigned long *colors);
    int (*create)(GX *, int w, int h, unsigned long fmt, unsigned long usage, GXSurface **);
    int (*free)(GXSurface *);
    int (*copy)(GXSurface *, GXRect, GXSurface *, GXRect, const GXColor *);
    int (*present)(GX *, const GXRect *);
    int (*flush)(GX *);
    int (*flip)(GX *, GXSurface *);
} G3D_Host;   /* 順に gfx2_draw_ident・screen・screen_info・create・free・copy・present・flush・flip */
```
- **GX に足す公開の口 1 本** (L1、U/surface.c、os32_gfx2_draw.h):
  `int gfx2_draw_ident(GX *g, GXSurface *s, unsigned long *a, unsigned long *ag, unsigned long *sid, unsigned long *sgen);`
  `s` が NULL なら `gx_live(g)` の後に `a`・`ag` だけを書き、`sid`・`sgen` に 0。`s` があれば今の `gx_bound_identity(s, …)` をそのまま呼ぶ (`s->gx` の owner が `g` の owner と違えば INVAL)。出力の番地が NULL なら INVAL。
- stub (sdk/g3d/stub.c): import は `{"libos32g3d", G3D_SHLIB_VERSION, 0}` (sdk/sndl/stub.c と同じ `.os32_imports` の置き方)。最初の呼び出しで頭を見る (magic、version = `G3D_SHLIB_VERSION`、`_rsvd[0]` = `OS32_SHLIB_PROTOCOL`、nfunc = `G3D_NFUNC`。違えば `OS32_ERR_VERSION` を返し、以後も同じ)。続けて表の 0 番を、CRT の `kapi` (libos32gfx2 が使っている物) で 1 回だけ呼ぶ。公開の 20 本は表の同じ名の番号を呼ぶだけ。`g3d_open` だけ、先頭に `&host` を足して渡す。
- 組み方 (build/shlib.mk に 6 行、ほかは今の規則のまま):
```make
SHLIBS := snd gui gui2 g3d
SHLIB_g3d_SRCS := $(addprefix userland/lib/g3d/,g3d_table.c g3d_list.c g3d_tl.c g3d_sw.c g3d_sw_tex.c g3d_sw_env.c g3d_asm.c g3d_asm_fp.c)
SHLIB_g3d_CFLAGS := -Iuserland/lib/g3d
SHLIB_g3d_ROOTS := __os32_shlib_header g3d_data_anchor
SHLIB_g3d_PACK := --c-table sdk/include/os32/os32_g3d_table.h
SHLIB_g3d_DEPS := sdk/include/os32/os32_g3d.h sdk/include/os32/os32_g3d_table.h userland/lib/g3d/g3d_int.h
```
  x86 は `-fPIC` を付けない (描き手の速さのため。生の像は `g3d_data_anchor` で data に届く)。
- tools/mkshlib.py に `--c-table <ヘッダ>` を足す (L1): ヘッダから `#define …_SHLIB_VERSION <数>` と、`…_ENTRIES(X)` の中の `X(` の数を読み、像の頭の version・nfunc と比べる。並びの照合はしない (並びは X の表の 1 か所だけ)。magic・頁の数・protocol・`.os32_kapi_layout` の印は今までどおり見る。
- 配備: userland/deploy.yaml に、libos32gui2.shlib の行と同じ形で `/sys/lib/libos32g3d.shlib` を足す。`gfxdiag.bin`・`g3ddemo.bin` を置く像には必ず一緒に置く (無いと exec が通らない)。
- **.shlib の中で使ってよい物**: KAPI、`-lc` の `memcpy`・`memset`・`strncmp`。**使わない物**: libm (`floorf`・`sqrtf`・`powf`・`log2f`・`sinf`)、libgcc が要る演算 (64 bit の割り算・余り、float と 64 bit 整数の変換、float から unsigned への変換)、`__builtin_sqrtf` (PowerPC 750 に命令が無く、関数の呼び出しになる)、`malloc` (確保は `kapi->mem_alloc`・`mem_free`)、MMX。64 bit の整数は、掛け算・足し引き・比べ・定数の桁ずらしだけ。
- **両機種で同じソース。** 違いは次の 3 つの中だけに置く: `g3d_le16`・`g3d_le32` (面へ書く語を LE にする。x86 は素通し、PowerPC は `__builtin_bswap16/32`)、float の bit 列の出し入れ (`union { float f; unsigned long u; }`)、ほかは無い。

#### B. 開く・閉じる・道 (L1)

`g3d_open(g, w, h, want, out)` の順 (途中で失敗したら、そこまでに作った物を逆の順に消して、その番号を返す。`*out` は書かない):

1. `g`・`out` が NULL、`w`・`h` が 1〜4096 の外、`want` > 3 は INVAL。
2. `G3D` を `mem_alloc` で取り 0 で埋める (無ければ NOSPC)。
3. `host->ident(g, NULL, &a, &ag, …)`。`kapi->gfx2_caps(a, &caps, sizeof caps)`。`kapi->gfx2_session_info(a, &session)`。画面の形式 `screen_fmt` = `session.transfer_fmt` (INDEX8・RGB565・XRGB8888 のどれか。ほかは NOSYS)。
4. `kapi->gfx2_ext_caps(a, ag, GFX2_EXT_LIST, &c)`。道:

| want | 条件 | 道 |
|---|---|---|
| AUTO | `c.now_hw` | FIXED。面が入らず NOSPC なら、返してから CPU で 1 回だけ開き直す |
| AUTO | `c.now_hw` = 0 かつ `c.now_sw` | CPU |
| CPU | `c.now_sw` | CPU |
| FIXED | `c.now_hw` | FIXED |
| PROGRAM | `c.now_hw` かつ `caps.vs_version` = 1 かつ `caps.ps_version` = 1 | PROGRAM |
| 上のどれでもない | | NOSYS |

   CPU が足りない機械では、カーネルが `now_hw`・`now_sw` を両方 0 で答える (U162)。ライブラリは CPU を自分で調べない。FIXED と PROGRAM の違いは、`g3d_program`・36 の lang 1・37・`g3d_fp_constant` を受けるかどうかだけ (FIXED と CPU では NOSYS)。
5. 色の形式 `fmt`: `screen_fmt` が RGB565 か XRGB8888 ならそれ。INDEX8 なら RGB565。深度 `zfmt`: 色が RGB565 なら Z16、XRGB8888 なら Z24S8。
6. 面を作る (装置の道では先に 7 の頂点の面を確保する):

| 道 | 画面 | 作る物 |
|---|---|---|
| CPU | 565・XRGB | 出す面 P = `host->create(g, w, h, fmt, GX_USAGE_CPU)`。**色の描き先は P そのもの** |
| CPU | INDEX8 | 色の面 M = `host->create(g, w, h, RGB565, GX_USAGE_CPU)`、出す面 P = `host->create(g, w, h, INDEX8, GX_USAGE_CPU)` |
| 装置 | 565・XRGB | 色 T と深度 Z = `kapi->gfx2_surface_create_ex` (2D、VRAM、用途 TARGET、1 段、1 標本、`tiling` 0)。P = `host->create(g, w, h, fmt, GX_USAGE_REUSE)` |
| 装置 | INDEX8 | T・Z は上と同じ。M は RGB565 の GART 面 (下記)。取れない時や装置で写せない時は `host->create(g, w, h, RGB565, GX_USAGE_REUSE)`、P = `host->create(g, w, h, INDEX8, GX_USAGE_CPU)` |

   装置の道の INDEX8 では、`caps.gart_bytes` ≠ 0 なら M を `gfx2_surface_create` (GART、用途 RENDER2D) で取り、T から M への等倍・全体の 2D COPY (SRCCOPY) を `gfx2_check_actual` で調べる。HW ならそれを使う。T が 2 の累乗の大きさで行の並びでなければ写せないので、行の並びの面 L (VRAM、`GX_USAGE_REUSE`) を 1 枚足し、T → L は 38 の COPY、L → M は 2D COPY にする。それも写せなければ GART の M を返し、L を M に使う。確保・照合の INVAL・NOSYS・NOSPC も従来の VRAM の M に戻す。M はどの道でも 1 枚。
   その前に、T から INDEX8 の P への 2D COPY を装置が受けるかを調べ、受ければ M を作らない (`index_hw`)。画面と同じ大きさなら P は `GX_USAGE_SCANOUT` 2 枚で flip、だめなら `GX_USAGE_REUSE` 1 枚。どちらも受けなければ面を返して上の M の道に進む。今これを受けるのは hal-emu だけ ([HAL_EMU_OFFLOAD_DESIGN](HAL_EMU_OFFLOAD_DESIGN.md) §3.3)。
   装置の道で `GX_USAGE_REUSE` の面が VRAM に取れなかった (`kapi->gfx2_surface_desc` の pool が VRAM でない) 時は NOSPC。面の sid は `host->ident(g, s, …)` で読む。
   装置の道で、`host->screen(g, …)` が 0、画面が 565 か XRGB、`w`・`h` が画面と同じなら、P を `GX_USAGE_SCANOUT` で 2 枚作る (flip 用)。この作り方が INVAL (L6 の前) か NOSYS・NOSPC なら、上の表の 1 枚に戻す (エラーにしない)。
7. CPU の道: 深度を `mem_alloc` (Z16 は `unsigned short` × w × h、Z24S8 は `unsigned long` × w × h)、1 行ぶんの配列 (§7.2「受け渡し」)。装置の道: 束の置き場 65536 B、頂点の面 4 枚 (各 262144 B、BUFFER、pool は GART。`caps.gart_bytes` = 0 の装置では VRAM の 1 枚で試しに描き、通った時だけその 1 枚を使う)。
8. 影を既定にする: 33・40・41 は全部 0、35 は全部の unit が外れ、36 は両方の段が固定、37 は無し、38 は `{op 0, ncolor 1, color[0] = {G3D_TARGET_COLOR}, depth = {G3D_TARGET_DEPTH}}`。行列は恒等、光は 0 個。

`g3d_close(d)`: 出していない束は捨てる (出したければ先に `g3d_flush`)。CPU の道の lock を外す → flip していたら `host->flip(g, NULL)` → 番号 1〜64 の物を消す → T・Z・頂点の面を `kapi->gfx2_surface_free` → P・L・M を `host->free` (GART の M は `kapi->gfx2_surface_free`) → メモリを返す。途中の失敗は最初の番号を控えて先へ進み、最後に返す。**`gfx2_draw_close(g)` より前に呼ぶ** (後では P・M がもう無い)。画面の mode を替えたら `g3d_close` → `g3d_open` をやり直す。

`g3d_info(d, route, caps)`: どちらの番地も NULL でよい。装置の道はカーネルの caps のまま。CPU の道は、カーネルの caps を写した上で次を上書きする: `tier3d_now` 1、`vs_version`・`ps_version` 0、`max_tex_w`・`max_tex_h` 1024、`max_tex_d` 1、`max_tex_stages` 2、`max_streams` 1、`max_rt` 1、`max_aniso` 0、`max_vp_const` 0、`max_samples` 1、`max_prim`・`max_index` 65535、`max_inline_words` 0、`y_bias_256` 0。

#### C. 文脈 G3D の中身 (L/g3d_int.h、L1。後の段は自分の欄だけを足す)

```c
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
    GXSurface *present[2], *mid;  unsigned long present_sid[2], mid_sid;  /* GART の時は mid_sid だけ */
    GXSurface *line;  unsigned long line_sid;                 /* T を行の並びに直す VRAM の面。GART の M と一緒の時だけ */
    unsigned long flip /* 0 写す 1 flip */, flipped /* 1 回でも flip した */, back /* 次に書く present[] */;
    unsigned long color_sid, depth_sid;                       /* 装置の道の T・Z */
    GFX2_3dRaster rs; GFX2_3dDepthStencil ds; GFX2_3dBlend bl; GFX2_3dTarget tg;   /* 影。sid の欄はライブラリの番号 */
    GFX2_3dTexture tx[16];  unsigned long prog[2];            /* prog[段] = プログラムの番号。0 = 固定 */
    GFX2_F32 vpc[468][4];   unsigned long vpc_n;              /* 37 の影と、書いた番号の最大 + 1 */
    unsigned char *list;    unsigned long used, open;         /* 束 (65536 B)。used は頭を含む byte */
    unsigned long vb_sid[4], vb, vpos, vb_locked, vb_used;    /* 頂点の面。vb_used は開いている束が指す面の bit */
    unsigned char *vb_va;
    struct g3d_obj obj[G3D_MAX_OBJECTS];
    G3D_Mat mv, proj, mvp;  G3D_Light light[G3D_MAX_LIGHTS];  unsigned long nlight;  G3D_Material mat;   /* L2 */
    void *tl;               unsigned long tl_cap;                                                         /* L2 の作業域 */
    struct g3d_sw sw;                                         /* L3a〜c (§7.2) */
    unsigned long pal[256]; unsigned char *lut, *lut_ok;      /* INDEX8 の画面: 色表の写しと 65536 個の表 */
};
```
G3D は約 40 KiB。1 つのアプリが 2 つ以上開いてよい (互いに独立)。

#### D. 束・状態・描く・消す (L1)

- **語の並び**: 記録の中の語 (埋めた頂点・定数・頂点のプログラムの語) は CPU の並びのまま。面の中 (頂点の面・index・fragment のプログラム・texture) は LE で、`g3d_le16`・`g3d_le32` を通して書く。
- **CPU の道は束を作らない。** `g3d_clear`・`g3d_draw_tlv` はその場で描く (`g3d_sw_clear`・`g3d_sw_draw`)。色の面は最初の `g3d_clear`・`g3d_draw_tlv` で `kapi->gfx2_lock(sid, 0, &va, &pitch)` し、`g3d_flush`・`g3d_frame`・`g3d_present`・`g3d_read`・`g3d_close` で unlock する。
- **束を開く** (装置の道。最初の `g3d_clear`・`g3d_draw_tlv`・`g3d_frame` の時): 置き場の頭に `GFX2_ExtList {h = {43, 後で}, check = 0}`、続けて影をこの順で書く: 38 → 33 → 40 → 41 → 36 (頂点、lang 1 の時だけ) → 36 (fragment、lang 1 の時だけ) → 35 (結んである unit を小さい順に) → 37 (`vpc_n` > 0 の時だけ、first 0・count `vpc_n`)。33・38・40・41 は既定と同じでも出す (比べない)。`caps.vs_version` が 2 なら 33 の写しから `GFX2_RS_FLAT` を落とす (FLAT は `g3d_draw_tlv` が展開する)。影の sid の欄は、書く時に面の sid に替える (`G3D_TARGET_COLOR` → T、`G3D_TARGET_DEPTH` → Z、1〜64 → その物の sid)。頂点の lang 1 の 36 は `h.bytes = offsetof(code) + 4 × words` で語を後ろに付ける。fragment の lang 1 の 36 は `sid`・`offset = slot × slot_bytes`・`words`・`in_mask`・`out_mask`・`control` をその物から入れ、`used` = 1 にする。lang 0 へ戻す 36 は `sid` 0 で語なし。束の頭でも途中でも、36 はこの同じ作り方で書く。
- **`g3d_state(d, record)`**: `h.code` が 33・35・36・37・38・40・41 でなければ INVAL。`h.bytes` は、33・35・38・40・41 が型の大きさ、36 が `offsetof(GFX2_3dProgram, code)`、37 が `offsetof(v) + 16 × count` と一致しなければ INVAL。
  - 35: `unit` ≥ 16 か `caps.max_tex_stages` 以上は INVAL。`sid` は 0 (外す) か kind 1 の番号 (違えば INVAL)。
  - 36: `stage` > 1・`lang` > 1 は INVAL。lang 0 は固定に戻す (ほかの欄を見ない)。lang 1 は道が PROGRAM でなければ NOSYS、`sid` は kind 2 でその段の番号 (違えば INVAL)。ほかの欄は見ない (束へは `g3d_program` に渡した値が出る)。
  - 37: 道が PROGRAM でなければ NOSYS。`count` ≥ 1、`first + count` ≤ `caps.max_vp_const` (違えば INVAL)。`vpc` に写し、`vpc_n` を広げる。
  - 38: `op` は 0 だけ (1 は INVAL。COPY は `g3d_mipmaps`・`g3d_frame` の中だけ)。sid は `G3D_TARGET_COLOR`・`G3D_TARGET_DEPTH`・kind 1 の番号・0。CPU の道は、既定と同じ中身だけを受け、ほかは NOSYS。
  - CPU の道は、§7.2「CPU の道が断る状態」に当たる記録をここで NOSYS にする (影は変えない)。
  - 通ったら影に写す。束が開いていれば、同じ記録 (sid を替えた物。36 は上の作り方) を束の終わりにも足す。足す場所が無ければ `g3d_flush` する (次に開く束の頭に新しい影が出るので、足さなくてよい)。
- **`g3d_clear(d, mask, argb, depth, stencil)`**: `mask` が 0・`GFX2_CLEAR_*` に無い bit は INVAL。描き先に無い物の bit は落とす (深度が Z16 の時の stencil = 2、色に α が無い時の 0x80)。落とした結果が 0 なら何もせず 0。深度は 0〜1 に止めてから、Z16 は `(unsigned long)(int)(depth × 65535 + 0.5)`、Z24S8 は `(int)(depth × 16777215 + 0.5)`。記録 39 `{mask, argb, 深度, stencil & 255}` を束に足す。
- **`g3d_draw_tlv(d, prim, v, n, index, ni)`**: `v` が NULL、`n` = 0、`index` があって `ni` = 0、index の値が `n` 以上は INVAL。`prim` は 1〜10 (ほかは INVAL)。CPU の道は 1・2・4・5・6・7 だけ (ほかは NOSYS)。頂点の数 (index があれば `ni`、無ければ `n`) がその図形の最小 (点 1、線 2、三角形 3) に足りなければ何もせず 0。端数 (線の奇数、三角形の 3 で割った余り) は捨てる。`caps.vs_version` が 2 で FLAT の時は、図形ごとにばらして最後の頂点の色と鏡面を写し、滑らかな塗りで送る (`prim` 3・8〜10 は NOSYS)。
  - 幅 `stride`: unit 1 に texture が結んであれば 40、無ければ 32。y に `caps.y_bias_256 / 256.0f` を足す。
  - **面に置く時** (頂点の面がある): 下の「切る」の 1 回分ごとに、要る byte = その回の頂点の数 × `stride` + (index があればその回の index の数 × 2 を 4 に切り上げ) を数え、頂点も index も毎回置き直す (`caps.gart_bytes` = 0 の装置では index は先に展開し、頂点だけを置く。いちばん大きい 6000 × 40 + 12000 = 252000 B が 256 KiB の面に入る)。今の面の残りに入らなければ次の面へ移る (下の「回す」)。頂点は 3d §3 の並びで、語ごとに `g3d_le32` (x・y・z・rhw・color・spec・s・t・[s2・t2])。index は頂点の後ろに `g3d_le16`。束に 34 (`n` = 4 か 5 個の属性、`sid` = 面、`offset` = 置いた位置 + 表の byte、`stride`、`inline_words` 0) と 32 (`first` 0、`count` = `ni` か `n`、index があれば `index_sid` = 同じ面・`index_off`・`index_bits` 16、`restart` 0) を足す。1 回の描きごとに 34 と 32 の組 (`first` は 0 だけなので、34 の `offset` で場所を指す)。
  - **束に埋める時** (頂点の面が無い): index は先に展開する。34 は全部の属性が `sid` 0、`inline_words = stride / 4 × 頂点の数`、後ろに頂点の語を CPU の並びのまま。32 は index 無し。
  - **切る**: 1 回に出す頂点の数の上限 `chunk` = min(`caps.max_prim`、6000、埋める時は `caps.max_inline_words / (stride / 4)`、束の残りに入る数)。index つきで `n` ≤ 6000 なら毎回 `n` 頂点の全部を置き、index を `chunk` (さらに `caps.max_index`) で切る。`n` > 6000 なら index を展開してから切る。切り方: 点は 1、線は 2、三角形は 3 の倍数。折れ線は最後の点を次の頭に持ち越す。輪 (3) は、切らずに入ればそのまま、入らなければ最初の点を最後に足した折れ線 (4) として切る。帯は偶数個の所で切り、最後の 2 点を次の頭に持ち越す。扇は中心と最後の点を次の頭に持ち越す。8・9・10 は切らない (上限を超えたら NOSYS)。
  - 束の残りが 34 + 32 + 切り方のいちばん小さい 1 回分 (埋める時の語。帯は 4 点、扇・三角形は 3 点) に足りなければ、先に `g3d_flush` して束を開き直し、`chunk` を計算し直してから足す。
- **頂点の面を回す**: 面は書く前に `kapi->gfx2_lock(sid, GFX2_LOCK_DISCARD, …)` (その面を指す前の束の fence をここで待つ)。`g3d_flush` は lock 中の面を全部 unlock してから束を出し、**次の面** (`vb = (vb + 1) & 3`、`vpos` = 0) へ移る。1 つの束の中で面がいっぱいになった時も次の面へ移る。移る先が、開いている束がもう指している面 (`vb_used` の bit) なら、先に `g3d_flush` する。
- **`g3d_flush(d)`**: CPU の道は unlock して 0。装置の道は、まず lock 中の頂点の面と fragment のプログラムの面を unlock する (束が開いていなくても)。束が開いていなければ 0。開いていれば、`h.bytes` = `used`、`kapi->gfx2_extended(a, ag, &list->h)`。戻りに関わらず束を閉じる (`open` = 0、`vb_used` = 0)。0 と IO 以外は何も積まれていない (3d §2.1)。その束に入れた描きは消えるので、アプリは状態を替えて出し直す。装置が断る組み合わせの NOSYS は、ここ (と、中で flush した `g3d_state`・`g3d_clear`・`g3d_draw_tlv`・`g3d_draw`) で返る。`check` = 1 の問い合わせはしない。
- 同じ絵の中で道を混ぜない (道は `g3d_open` で決まり、変わらない)。

#### E. texture・プログラム (L1。CPU の中身は L3b)

- **`g3d_texture(d, spec, id)`**: 空きの番号が無ければ NOSPC。`spec->pool` は見ない (ライブラリが決める: BUFFER は `caps.gart_bytes` ≠ 0 なら GART、ほかは VRAM)。`zero[]` が 0 でなければ INVAL。装置の道は `kapi->gfx2_surface_create_ex` の戻りをそのまま返す。CPU の道は、2D・`d` 1・`samples` 1・`tiling` 0・用途が TEXTURE だけ・`w` と `h` が 2 の累乗で 1024 まで・`levels` 1〜11 で (max(w, h) の段の数) まで・形式が RGB565・XRGB1555・ARGB1555・ARGB4444・XRGB8888・ARGB8888・L8 のどれか、でなければ NOSYS。段ごとに `w × h × 4` B を `mem_alloc` し 0 で埋める。
- **`g3d_upload(d, id, level, face, slice, pixels, pitch)`**: `pixels` は面の形式の画素を **CPU の並びの語** で (16 bit の形式は `unsigned short`、32 bit は `unsigned long`、L8 は byte、圧縮は byte の列のまま)。`pitch` は 1 行の byte。範囲の外は INVAL。装置の道: 面が RAW でなければ lock して、`layout.level[level].off + face × layout.face_bytes + slice × layout.level[level].slice_bytes` から 1 行ずつ `g3d_le16/32` で書き、unlock。RAW なら、同じ形式・その段の大きさ・1 段・GART・用途 STAGING の面を `gfx2_surface_create_ex` で作り、そこへ書いて、束 (38 の COPY だけ) で段へ写し、面を消す。VOLUME の RAW の面も同じ道 (作業用の面は 2D で 1 枚の大きさ)。CPU の道: §7.2「texture の持ち方」で 0xAARRGGBB に広げて置く (`face`・`slice` は 0 だけ)。
- **`g3d_mipmaps(d, id)`**: CPU の道は `g3d_sw_mipmaps`。装置の道は、kind 1 の 2D・CUBE で形式が RGB565・XRGB8888・ARGB8888・L8 の物だけ (ほかは NOSYS)。開いている束を `g3d_flush` してから、段 l = 1 〜 levels − 1 の順に、面 (CUBE は 6 つ) ごとに 38 の COPY `{op 1, filter 1, src = {sid, l − 1, 面}, dst = {sid, l, 面}, 矩形 = それぞれの段の全体}` 1 つだけの束を出す。0 なら次へ、NOSYS と 0 以外はその番号を返す。**NOSYS の段 (小さい段。3d §2.3) は CPU で埋める**:
  1. 段 l − 1 を読む。面が RAW でなければ、その面を lock して直に読む。RAW なら、同じ形式・段 l − 1 の大きさ・1 段・2D・VRAM・用途 TEXTURE の仮の面 (線形になる) へ等倍の COPY で出し、それを lock して読む (COPY の先に GART は使えない)。
  2. 2 × 2 (幅か高さが 1 の時は 2 つ) を、その形式の成分ごとに平均する。丸めは `g3d_sw_mipmaps` と同じ (4 つは + 2 して 4 で割る、2 つは + 1 して 2 で割る)。
  3. 段 l へ書く道は `g3d_upload` と同じ (RAW なら GART の STAGING の面から等倍の COPY)。仮の面は終わりに消す。
- **`g3d_program(d, head, code, consts, nconst, id)`**: 道が PROGRAM でなければ NOSYS。`head->lang` ≠ 1、`head->stage` > 1、`words` が段の範囲 (3d §2.2 の 36) の外は INVAL。`head`・`code`・`consts` を写して持つ。頂点: 面は作らない。fragment: `slot_bytes` = (`words × 4` を 64 に切り上げ)、用途 BUFFER・**置き場 VRAM** の面 `slot_bytes × 16` B を作り (手本も VRAM。GART から読めるかは確かめていない)、枠 0 に語を `g3d_le32` で書く。
- **`g3d_free(d, id)`**: 先に `g3d_flush`。影がその番号を指していれば、その欄を既定に戻す (35 は外す、36 は固定、38 は既定の描き先)。面を `kapi->gfx2_surface_free`、メモリを返し、番号を空きにする。

#### F. 出す (L1)

- **`g3d_frame(d, sid)`** — 描き終えた 1 枚を出す面 P に揃え、P の sid を返す。
  1. CPU の道: unlock。装置の道で M が GART なら、L があれば T → L の 38 の COPY を足し、`g3d_flush` の後、上で調べた 2D COPY を `gfx2_submit` で出す。完了は GeForce では submit の中、ほかは次の M の lock で待つ。ほかの装置の道では束の終わりに 38 の COPY `{op 1, filter 0, src = {T}, dst = {M があれば M、無ければ P}, 等倍で全体}` を足して `g3d_flush` (束が開いていなければ、COPY だけの束を出す)。
  2. INDEX8 の画面 (`index_hw` の時は束を出した後、T → P の 2D COPY を出すだけ): M を `GFX2_LOCK_READONLY`、P を `GFX2_LOCK_DISCARD` で lock し、565 → 色表の番号に直して書く。色表は `kapi->gfx2_palette_get(a, 0, session.colors, pal)` で毎回読み、前と違えば表を空にする。表は RGB565 の全 16 bit を鍵にした 65536 個で、使った所だけ埋める (`lut_ok` が印)。選ぶ番号は R・G・B の差の 2 乗の和が最小の物 (同じなら小さい番号)。散らし (dither) はしない。
  3. flip の時は P = `present[back]`。`*sid` に P の sid。
- **`g3d_present(d, x, y)`** — `g3d_open` に渡した GX の画面へ出す。`host->screen` が 0 でなければその番号を返す (attach の GX は INVAL)。`g3d_frame` → flip の時 (`x`・`y` が 0 でなければ INVAL): `host->flip(gx, present[back])`。0 なら `back ^= 1`、`flipped` = 1。**最初の 1 回が 0 以外なら、`flip` = 0 にして下の「写す」へ進む** (以後ずっと写す)。2 回目からの失敗はそのまま返す。写す時: 矩形 (x, y, w, h) を画面 (`host->screen_info`) で切り、`host->copy(画面, 切った矩形, P, 元の同じ所, NULL)` → `host->present(gx, &矩形)` → `host->flush(gx)`。
- **窓へ出す時**はアプリが `g3d_frame` の sid を `os32gui_surface_copy_sid` (§7.4) に渡し、`os32gui_commit` を呼ぶ。
- **`g3d_read(d, x, y, w, h, argb)`**: 矩形が (0, 0, d->w, d->h) の中でなければ INVAL。CPU の道: 色の面 (M があれば M、無ければ P) を読む。装置の道: `g3d_frame` の 1 と同じ転送をした先を `GFX2_LOCK_READONLY` で lock して読む (INDEX8 の画面では M、`index_hw` なら T。565・XRGB の画面では P)。565 は上位の bit の繰り返しで 8 bit に広げ、α は 0xff。

### 7.1a 変換・照明・切り落とし (L2、L/g3d_tl.c)

- **`g3d_matrix(d, which, m)`**: `which` > 1・`m` が NULL は INVAL。写して、`mvp = proj × mv` を作り直す。掛け算は `(A × B).m[r][c] = Σk A.m[r][k] × B.m[k][c]`。
- **`g3d_lights(d, l, n, m)`**: `n` > 8、`n` > 0 で `l` が NULL は INVAL。`m` が NULL なら材質は ambient = diffuse = (1, 1, 1, 1)、specular = 0、power = 0。写すだけ。
- **`g3d_draw(d, prim, v, n, index, ni)`**: 引数の検査は `g3d_draw_tlv` と同じ。`prim` は 1・2・4・5・6・7 (3・8・9・10 は NOSYS)。束・面には直に触らず、`caps.vs_version` が 2 で、頂点の面があり、FLAT でなく、段 1 の texture が無い時は、変換せずに 44 byte の頂点のまま 36 (lang 2)・37・34・32 で送る。ほかは CPU が変換し、できた `G3D_TLV` を `g3d_draw_tlv(d, 1 か 2 か 5, …, NULL, 0)` へ渡す。
  1. 作業域 (`d->tl`、`n + 192` 個ぶん × 40 B)。足りなければ `mem_alloc` で取り直す (取れなければ NOSPC。何も出していない)。
  2. 頂点ごとに 1 回: `clip = mvp × (x, y, z, 1)`。照明 (下)。s・t・s2・t2 はそのまま。
  3. 図形に分ける: 帯の i 番 (0 から) は、偶数が (i, i+1, i+2)、奇数が (i+1, i, i+2)。扇は (0, i+1, i+2)。折れ線は (i, i+1)。
  4. 33 の影に FLAT があれば、切る前に、その図形の最後の頂点の色と鏡面をほかの頂点へ写す。
  5. 切り落とし (clip の空間、面は順に x ≥ −w、x ≤ w、y ≥ −w、y ≤ w、z ≥ 0、z ≤ w)。点は外なら捨てる。線は両端を切る。三角形は、全部の頂点が中ならそのまま、全部が同じ面の外なら捨て、ほかは面ごとに多角形を切る (9 頂点まで)。交点は `t = da / (da − db)` で、**中の頂点 a から外の頂点 b へ**取る (隣の三角形と同じ点になる)。座標・色 (成分ごとに float)・鏡面・s・t を直線で補う。切った多角形は扇 (0, i, i+1) に分ける。
  6. 画面へ: viewport は影の 33 の `vx`・`vy`・`vw`・`vh` (`vw` = 0 なら今の描き先の大きさ)。`x = vx + (cx / cw + 1) × vw / 2`、`y = vy + (1 − cy / cw) × vh / 2`、`z = cz / cw`、`rhw = 1 / cw`。
  7. 192 個の置き場が埋まるごと (三角形は 3 の倍数、線は 2 の倍数で) と、最後に `g3d_draw_tlv` を呼ぶ。0 以外が返ったらそこで返す (前に渡した分は出たまま)。
- **決まり**: 列ベクトル。深度は 0〜w (割った後 0〜1)。画面の y は下向き (clip の y が上)。視点の空間は −z の向きを見る。33 の `scale`・`translate`・`znear`・`zfar` は使わない。
- **照明** (`nlight` = 0 なら、色は頂点の色のまま、`spec` = 0xff000000):
  - `Pe = mv × (x, y, z, 1)` の xyz、`N = normalize(mv の左上 3×3 × (nx, ny, nz))`。mv は回転・移動・一様な拡大だけと決める (逆転置は作らない)。
  - 光の `pos` は視点の空間の値で、変換しない。kind 0: `L = normalize(pos)` (光のある向き)、`att` = 1。kind 1: `Lv = pos − Pe`、`L = normalize(Lv)`、`att = range > 0 ? max(0, 1 − |Lv| / range) : 1`。
  - `H = normalize(L + (0, 0, 1))`。`p` = `(int)(power + 0.5)` を 0〜128 に止めた整数。`x^p` は2 乗のくり返し (p = 0 は 1)。
  - `A = Σ ambient`、`D = Σ att × max(N·L, 0) × color`、`S = Σ (N·L > 0 の光だけ) att × max(N·H, 0)^p × color`。
  - 出す色 RGB = 頂点の色 × (材質の ambient × A + 材質の diffuse × D)、α = 頂点の α × 材質の diffuse[3]。鏡面 RGB = 材質の specular × S。どれも 0〜1 に止めて `(int)(v × 255 + 0.5)`。`spec` = 0xff000000 | 鏡面 (霧の係数は 255 = 霧なし。`g3d_draw` は霧を作らない)。鏡面を絵に足すには、アプリが 33 に `GFX2_RS_SPECULAR` を立てる。
  - `normalize`: `g3d_rsqrt(x)` = bit 列 `i = 0x5f3759df − (i >> 1)` の後に `y = y × (1.5f − 0.5f × x × y × y)` を 2 回。長さの 2 乗が 1e−20 より小さい時は、N は (0, 0, 0)、L は (0, 0, 0) (光源と頂点が重なる時は環境光だけ残る)、H は (0, 0, 1)。

### 7.2 CPU の描き手の範囲 (L3a・L3b)。**Rage の列と同じ**で、これより広げない

| 物 | 範囲 |
|---|---|
| 使う条件 | `gfx2_ext_caps(43).now_sw` = 1 (MMX Pentium 以上、PowerPC は常に) かつ `now_hw` = 0 |
| 色の置き場 | 出す面 P (565 か XRGB、SYSMEM)。INDEX8 の画面では 565 の面 M。SDK の lock で触る。深度 (u16 か u32)・texture はライブラリのメモリ |
| 図形 | 点・線・折れ線・三角形・帯・扇。固定の頂点と固定の fragment だけ |
| 塗る規則 | 左と上の辺を含む。画素の中心で採る。s・t・色は 1/w で補正 (s・t は 16 画素ごとに割り、間は直線)、z は直線 |
| texture | 2 の累乗・1024 まで・2 段・形式 1555 565 4444 8888 L8・端 0〜3・最近傍/双線形・mip 無し/最近傍/線形 (LOD は三角形ごとに 1 つ) |
| env・鏡面・霧・鍵 | 3d §3 のとおり |
| 深度・stencil | Z16・Z24S8、比べ 0〜7、op 0〜5 |
| 混ぜ | α の比べ、係数 0〜10、式 0・3、成分の mask |
| 枠 | scissor・viewport・捨て・平ら/滑らか・模様 |
| MMX | 使わない (使える CPU の線引きは MMX Pentium 以上だが、ライブラリは MMX の命令を持たない) |

#### 浮動小数点を使う所と使わない所
- 使う (三角形ごと・1 行ごと・16 画素ごと): 頂点の丸め、面積、辺の x、傾き、1 行の頭の値、16 画素ごとの 1/w の割り算、LOD の比。
- 使わない (画素ごと。全部 32 bit の整数): z・色・texel の座標の足し込み、texel の取り出しと重み、env・鏡面・霧・混ぜ、比べ、面への書き。
- float → 整数は `(int)` だけ。`g3d_floor(v)` = `i = (int)v; return i − (v < (float)i);`、`g3d_ceil(v)` = `−g3d_floor(−v)`。
- x87 は拡張精度、PowerPC は単精度で計算するので、辺の上の画素と色が両機種で 1 段ずれる事がある。

#### 受け渡し (L3a が L/g3d_int.h に置く。L3b・L3c は中身を足さない)
```c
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
```
`g3d_sw_draw` の頭で: 結んである unit ごとに `g3d_sw_texture(d, unit)`、既定でない状態 (texture・SPECULAR・FOG・STIPPLE・41 の `flags`・`mask_off`) があれば `g3d_sw_combine(d)` を呼ぶ。どちらかが 0 以外ならその番号を返す (何も描かない)。この 2 本が `need` を立てる。
1 行の順: (1) L3a が `col`・`spc` を埋め、`kill` を 0 に → (2) `need` の bit 0・1: `g3d_sw_tex_span` → (3) bit 2: `g3d_sw_combine_span` (模様・鍵・env・鏡面・霧・α の比べ。捨てる画素は `kill`) → (4) L3a が stencil・深度の比べと書き (落ちた画素は `kill`) → (5) bit 3: `g3d_sw_blend_span` (混ぜ・成分の mask。`col` を最後の値にする) → (6) L3a が `kill` でない画素を面へ書く。

#### 描く範囲と、CPU の道が断る状態
- 描く範囲 = 描き先 ∩ viewport (`vw` = 0 なら全体) ∩ scissor (SCISSOR の時)。負の始点・はみ出しは切る。空なら何も描かずに 0。`g3d_sw_clear` もこの範囲 (viewport を除く: 描き先 ∩ scissor) だけを消し、stencil は書きの mask を見ずに全部の bit を書く。
- **NOSYS にする状態** (`g3d_state` が見る): 33 の OFFSET_*・LINE_SMOOTH・POLY_SMOOTH・TWO_SIDE・DEPTH_CLAMP・MULTISAMPLE・ALPHA_COVERAGE・ALPHA_ONE、`fill_front`・`fill_back` ≠ 0、`clip_planes`・`sample_off`・`sprite` ≠ 0、`point_size` が 0 と 1.0 以外、`line_width` が 0 と 8 以外。35 の unit 2 以上は CPU では §7.1 の上限検査が先で INVAL。35 の wrap 4〜7、`aniso` > 1、UNNORMALIZED・SRGB・COMPARE、KEY (unit 0 で min = mag = mip = 0 の時だけ通す)。36 の lang 1、37。38 の既定でない描き先。40 の「裏は別の組」・「深度の範囲」・op 6 と 7・Z16 の時の stencil。41 の logic op、`src_rgb` ≠ `src_a`・`dst_rgb` ≠ `dst_a`・`eq_rgb` ≠ `eq_a`、式 1・2・4、係数 11〜14。
- 見ない欄: 41 の dither (散らさない)、`mask_off` の bit 4 以上、35 の `wrap_r`。

#### 三角形 (L3a)
1. 頂点の x・y を 1/16 画素に丸める: `x = g3d_floor(x × 16 + 0.5f) × 0.0625f`。z は 0〜1 に止める。
2. 面積 `A = (x1 − x0)(y2 − y0) − (x2 − x0)(y1 − y0)`。0 なら描かない。A > 0 が画面で時計回り。表は、FRONT_CCW が無ければ時計回り、あれば反時計回り。`cull` 1 は表、2 は裏、3 は両方を捨てる。
3. 帯の i 番は偶数が (i, i+1, i+2)、奇数が (i+1, i, i+2)。扇は (0, i+1, i+2)。**平らな塗り (FLAT) は、色・鏡面・霧にその三角形の最後の頂点 (i+2) の値を使う。**
4. **左と上の辺を含む**: 画素 (i, j) の中心は (i + 0.5, j + 0.5)。y で並べた上・中・下の頂点 (同じ y は x の小さい方が上) について、行は `j = g3d_ceil(y上 − 0.5)` から `g3d_ceil(y下 − 0.5) − 1` まで。行の中心 `yc = j + 0.5` での辺の x は `xa + (yc − ya) × (xb − xa) / (yb − ya)` で、**a はその辺の上の頂点、b は下の頂点** (どの三角形から見ても同じ式になり、隣と重ならず、すき間も出ない)。長い辺 (上→下) と、`yc < y中` なら (上→中)、ほかは (中→下) の 2 つの x の小さい方を `xl`、大きい方を `xr` として、画素は `i = g3d_ceil(xl − 0.5)` から `g3d_ceil(xr − 0.5) − 1` まで。描く範囲で切る。
5. 傾き: 値 f の `dfdx = ((f1 − f0)(y2 − y0) − (f2 − f0)(y1 − y0)) / A`、`dfdy = ((f2 − f0)(x1 − x0) − (f1 − f0)(x2 − x0)) / A`。画素の中心の値は `f0 + (i + 0.5 − x0) dfdx + (j + 0.5 − y0) dfdy`。
6. **深度** (直線): 31 bit の固定小数点。Z16 は `z × 65535 × 32768`、Z24S8 は `z × 16777215 × 128` を `(int)` にする。1 行の頭を float から作り、画素ごとに `(int)(dzdx × 倍率)` を足す。0 と最大の間に止め、置く値は Z16 が `>> 15`、Z24 が `>> 7` (切り捨て)。
7. **色・鏡面・霧・s・t** (1/w で補正): `f × rhw` と `rhw` を直線で進め、1 行の左端から 16 画素ごと (と右端) で `f = (f × rhw) / rhw` を割って出し、間は 16.16 の固定小数点 (色は 0〜255 × 65536、s・t は L3b) の直線。色は固定小数点に直す時に丸め誤差を補うため 64 を足し、`>> 16` して 0〜255 に止める。

#### 線・点 (L3a)。太さ 1 だけ
- 線: `|dx| ≥ |dy|` なら x を主に、左の端を a にして、列 `i = g3d_ceil(xa − 0.5)` から `g3d_ceil(xb − 0.5) − 1`、行は `g3d_floor(ya + (i + 0.5 − xa) × dy / dx)`。ほかは y を主に、同じ形。z・色・s・t は主の向きに直線 (1/w の補正なし)。長さ 0 は描かない。FLAT は 2 つ目の頂点の色。
- 点: 画素 (`g3d_floor(x)`, `g3d_floor(y)`)。
- 線と点に模様は効かない。texture の LOD は 0。

#### 深度と stencil (L3a)
- 比べ `CMP(func, 左, 右)`: 0 偽、1 左 < 右、2 =、3 ≤、4 >、5 ≠、6 ≥、7 真。
- stencil (`flags` の 4、Z24S8 の時だけ): `CMP(func, ref & mask, 置いてある値 & mask)`。落ちたら `fail` の op を行い、画素を捨てる。通って深度で落ちたら `zfail`、両方通ったら `zpass`。op: 0 そのまま、1 = 0、2 = ref、3 = +1 (255 で止まる)、4 = −1 (0 で止まる)、5 = 反転。書くのは `wmask` の bit だけ。
- 深度 (`flags` の 1): 切なら比べも書きもしない。入なら `CMP(zfunc, 新しい z, 置いてある z)`、通って `flags` の 2 があれば書く。

#### texture の持ち方と採り方 (L3b)
- 置く時 (`g3d_sw_upload`) に 0xAARRGGBB へ広げる。565: R・B は `v << 3 | v >> 2`、G は `v << 2 | v >> 4`、α 255。1555: 色は 565 の R と同じ、α は XRGB が 255、ARGB が bit 15 で 255 か 0。4444: `v << 4 | v`。XRGB8888: α 255。L8: R = G = B = L、α 255。
- texel の座標は 20.12 の固定小数点。16 画素ごとの所で `u = s × W × 4096` (W・H は段 0 の幅・高さ) を ±2^31 の中に止めて `(int)` にし、間は直線。段 l では `u >> l`。
- 最近傍: 番号 = `u >> 12`。双線形: `ub = u − 2048`、番号 `ub >> 12` とその次、重みは `(ub >> 4) & 255` (8 bit)。横に `(c0 × (256 − f) + c1 × f)`、続けて縦に同じ形で重ね、`>> 16`。成分ごと。
- 端 (番号 i、大きさ S): 0 = `i & (S − 1)`、1 = `m = i & (2S − 1)` が S 以上なら `2S − 1 − m`、2 = 0〜S − 1 に止める、3 = 外なら `border` の色。
- **LOD は三角形ごとに 1 つ** (`g3d_sw_lod`): `r = |(s1 − s0)(t2 − t0) − (s2 − s0)(t1 − t0)| × W × H / |A|`。r ≤ 0 は拡大。r の bit 列から `e = (bits >> 23) − 127`、`m = (bits >> 15) & 255` を出し、`lod = ((e × 256 + m) >> 1) + lod_bias` (1/256 段。log2 を指数と仮数の上 8 bit の直線で代える)。`lod_min` と `lod_max` (0 は上限なし)、0 と (段の数 − 1) × 256 で止める。
- `lod` ≤ 0: 段 0 を `mag` で。`lod` > 0: `min` で採り、`mip` 0 は段 0、1 は段 `(lod + 128) >> 8`、2 は段 `lod >> 8` と次の段を `lod & 255` の重みで混ぜる (最後の段なら 1 つだけ)。
- `g3d_sw_mipmaps`: 次の段の texel = 前の段の 2 × 2 の成分ごとの `(a + b + c + d + 2) >> 2`。前の段の幅か高さが 1 なら 2 つの `(a + b + 1) >> 1`。

#### 画素の中の順と丸め (L3c)
`mul8(a, b)` = `t = a × b + 128; (t + (t >> 8)) >> 8` (255 で正しく割る)。
1. 模様 (STIPPLE、三角形だけ): `stipple[y & 31]` の bit `31 − (x & 31)` が 0 なら捨てる。
2. 鍵 (unit 0 の TX_KEY): texel の RGB が `key` と同じなら捨てる。
3. env を段 0、1 の順に (3d §3 の表)。掛ける = `mul8`、decal = `mul8(C, 255 − Ta) + mul8(T, Ta)`、混ぜる = `mul8(C, 255 − T) + mul8(E, T)`、足す = `min(C + T, 255)`。
4. 鏡面 (SPECULAR): `min(RGB + 鏡面, 255)`。 5. 霧 (FOG): `mul8(RGB, f) + mul8(fog_color, 255 − f)`、f = `spc >> 24`。
6. α の比べ (`flags` の 1): `CMP(afunc, α, aref)` が偽なら捨てる。
7. (L3a の stencil・深度)
8. 混ぜ (`flags` の 2 があり、bit 8 が無い時): 係数 0 = 0、1 = 255、2 = 元、3 = 255 − 元、4 = 元の α、5 = 255 − 元の α、6 = 255 (先の α。565・XRGB に α は無いので 1 とする)、7 = 0、8 = 先、9 = 255 − 先、10 = 0。先に α は無いので RGB だけ計算し、2・3・8・9 以外は画素ごとに 1 度だけ求める。式 0 = `min(mul8(元, Fs) + mul8(先, Fd), 255)`、3 = `max(mul8(元, Fs) − mul8(先, Fd), 0)`。先の色は面から読む (565 は上位の bit の繰り返しで広げる)。
9. 成分の mask (`mask_off` の bit 0〜3 = R・G・B・A): 立っている成分は先の値のまま。 A は無視し、A だけの mask では先を読まない。
10. 書く: XRGB8888 は `0xff000000 | RGB`、565 は `(R >> 3) << 11 | (G >> 2) << 5 | B >> 3` (切り捨て)。`g3d_le32`・`g3d_le16` を通す。

#### 装置と合う所・合わない所
| 物 | CPU の道 | 装置 (GeForce・Rage) |
|---|---|---|
| 塗る規則 | 左と上を含む、中心で採る、頂点は 1/16 画素 | 同じ規則。頂点の小数の bit 数は確かめていない (辺の上の画素が 1 つ違う事がある) |
| env・鏡面・霧・鍵・比べ・stencil の op・混ぜの係数と式 | 3d §3 と上の式 | 同じ (3d §3 が両方の決まり)。丸めは確かめていない (1 段の差) |
| 色・s・t の補正 | 16 画素ごとに割り、間は直線 | 画素ごと。奥へ急に傾いた面で texel がずれる |
| LOD | 三角形ごとに 1 つ | 画素ごと。mip の境目の位置が違う |
| 双線形の重み | 8 bit | 確かめていない |
| 深度 | 切り捨て。範囲の外の z は 0〜1 に止める | 丸めは確かめていない。範囲の外は切り落とす |
| 565 へ書く | 切り捨て、散らさない | dither の旗で散らす |
| 平らな塗りの頂点 | 最後の頂点 | 確かめていない。G4・R8d が最初の三角形で見て、最後の頂点に揃える |
| 模様の bit | bit 31 が左、行は上から | 手本は語をそのまま装置へ送る。左右と上下は確かめていない |
| 線・点 | 太さ 1、上の式 | 端の画素は合わせない |
受入の「成分ごとの差は 8 まで」は、この違いを吸う幅。

### 7.3 NV40 の組立て (L4a = 頂点と共通の読み取り、L4b = fragment と定数)
`int g3d_asm(unsigned long stage, const char *text, GFX2_3dProgram *head, unsigned long *code, unsigned long max_words, G3D_AsmConst *consts, unsigned long *nconst);`

#### 文 (両方の段で同じ)
- 文字は ASCII。行は `\n` で分ける (`\r` は読み飛ばす)。`#` から行の終わりまでは注釈。空の行は飛ばす。1 行は 255 文字まで。命令と条件は大文字、ほかは小文字。空白とタブは語の間に自由に置ける。
- 命令の行: `OP[.sat][.c] 先[.mask], 源[, 源[, 源]] [(条件[.並び])]`
  - `.sat` = 0〜1 に止める。`.c` = 結果で条件の置き場を書く。
  - `(条件.並び)` = 条件の置き場がその条件の成分だけ書く (条件は EQ NE LT LE GT GE、並びは下の「並び」。省けば xyzw)。BRA・CAL・RET・KIL ではその命令を行う条件。
  - 先: `r0`〜`r31`。頂点は `o.pos`・`o.col0`・`o.col1`・`o.bfc0`・`o.bfc1`・`o.fog`・`o.psz`・`o.tex0`〜`o.tex7`。fragment は `o.color`・`o.depth`。`.mask` は x y z w をこの順に 1〜4 文字 (省けば xyzw)。
  - 源: `[-]` + 物 + `[.並び]`、または絶対値 `[-]|物[.並び]|`。並びは x y z w の 1 文字 (4 つに広げる) か 4 文字 (省けば xyzw)。
  - 物: `r0`〜`r31`。頂点の入力 `in.pos` `in.weight` `in.normal` `in.col0` `in.col1` `in.fog` `in.tex0`〜`in.tex7` (番号 0・1・2・3・4・5・8〜15)。fragment の入力 `in.pos` `in.col0` `in.col1` `in.fog` `in.tex0`〜`in.tex7` `in.face` (番号 0・1・2・3・4〜11・14)。頂点の定数 `c[n]` (n は 0〜467)。fragment の定数 `{a, b, c, d}` (数は 1〜4 個、足りない所は 0) か、前の行で決めた名前。
  - 数は 10 進の `[-]数字[.数字]` だけ (指数は無い)。整数部と小数部を float で足して作る。
  - TEX・TXP・TXB・TXL の 2 つ目は `tex2D n`・`tex3D n`・`texcube n` (n は 0〜15。種類の語は読むだけで、語には n だけが入る)。
- fragment だけ: `!名前 = {a, b, c, d}` (名前は英字で始まる 15 文字まで、32 個まで、使う行より前)、`IF 源` (源の x が 0 でなければ中を行う)・`ELSE`・`ENDIF` (入れ子は 8 まで)、`REP n` (1〜255)・`ENDREP`、`KIL` (無条件)・`KIL 源` (源のどれかの成分が負なら捨てる)。
- 頂点だけ: `名前:` (飛び先。32 個まで。最後の行には置けない)、`BRA 名前`・`CAL 名前`・`RET`。
- 1 つの命令に、入力は 1 種類、定数は 1 つまで (語の欄が 1 つずつしか無い)。違えば誤り。
- **戻り**: 0。文の誤りは INVAL で、`head->offset` に行の番号 (1 から) を入れる。`code` か `consts` に入らなければ NOSPC。`*nconst` は、呼ぶ時に `consts` の個数、戻る時に書いた数 (頂点は見ない。NULL でよい)。`stage` > 1・`text`・`head`・`code` が NULL は INVAL。
- **出力**: `head` = `{h = {36, offsetof(code) + (頂点なら 4 × words)}, stage, lang 1, sid 0, offset 0, words, in_mask, out_mask, control}`、`code` に語 (CPU の並び)。

#### 頂点の語 (L4a。1 命令 4 語。欄は M nv40_vertprog.h、作り方は M nvfx_vertprog.c の emit_src・emit_dst・nvfx_vp_emit)
- 源の 17 bit: bit 0〜1 = 種類 (r 1、入力 2、定数 3)、bit 2〜7 = r の番号、bit 8〜9 = 並びの w、10〜11 = z、12〜13 = y、14〜15 = x (成分は x 0・y 1・z 2・w 3)、bit 16 = 符号の反転。使わない源は 0x1b02 (入力・xyzw)。
- word 0: bit 2〜9 = 条件の並び (w・z・y・x の順に 2 bit)、10〜12 = 条件 (FL 0、LT 1、EQ 2、LE 3、GT 4、NE 5、GE 6、TR 7。無ければ 7 と xyzw)、13 = 条件で行う (TR 以外の時)、14 = `.c`、29 = ベクトルの `.c` (X1b で確かめる)、15〜20 = ベクトルの先の r (無ければ 0x3f)、21・22・23 = 源 0・1・2 の絶対値、26 = `.sat`、30 = ベクトルの結果を出力へ。
- word 1: bit 0〜7 = 源 0 の上 8 bit (`源0 >> 9`)、8〜11 = 入力の番号、12〜20 = 定数の番号 (9 bit)、22〜26 = ベクトルの命令、27〜31 = スカラーの命令。
- word 2: bit 0〜5 = 源 2 の上 6 bit (`源2 >> 11`)、6〜22 = 源 1、23〜31 = 源 0 の下 9 bit。
- word 3: bit 0 = 終わり、2〜6 = 出力の番号 (pos 0、col0 1、col1 2、bfc0 3、bfc1 4、fog 5、psz 6、tex n は 7 + n。先が r か無しなら 0x1f)、7〜11 = スカラーの先の r (無ければ 0x1f)、12 = スカラーの結果を出力へ、13〜16 = ベクトルの mask (bit 16 が x、13 が w)、17〜20 = スカラーの mask (bit 20 が x、17 が w)、21〜31 = 源 2 の下 11 bit。
- ベクトルの命令 (word 3 の 7〜11 は 0x1f。**先が出力の時は bit 12 も立てる** — 動いている 2 命令のとおり): MOV 1 (源 0)、MUL 2・DP3 5・DPH 6・DP4 7・DST 8・MIN 9・MAX 10・SLT 11・SGE 12 (源 0・1)、ADD 3 (1 つ目を源 0、2 つ目を**源 2** の欄へ)、MAD 4 (源 0・1・2)。
- スカラーの命令 (word 0 の 15〜20 は 0x3f。源は**源 2** の欄へ): RCP 2、RSQ 4、EXP 5、LOG 6、LIT 7。BRA 9・CAL 11・RET 12 は源なし。
- 飛び先 (BRA・CAL): 命令の番号 t (0〜511) を、word 2 の bit 0〜5 に `t >> 3`、word 3 の bit 29〜31 に `t & 7`。
- 終わり: 最後の命令の word 3 に bit 0。
- `in_mask` = 使った入力の番号の bit。`out_mask` = 書いた出力の bit (col0 0、col1 1、bfc0 2、bfc1 3、fog 4、psz 5、tex n は 14 + n。pos は bit なし)。`control` = 0。`words` = 4 × 命令の数 (4〜2048)。
- 机の上の確かめ (書いた人が 1 回): `MOV o.pos, in.pos` が 401f9c6c 0040000d 8106c083 6041ff80、`MOV o.tex0, in.tex0` (最後の行) が 401f9c6c 0040080d 8106c083 6041ff9d になる。

#### fragment の語 (L4b。1 命令 4 語、定数を使う命令は後ろに 4 語。欄は M nvfx_shader.h、作り方は M nvfx_fragprog.c の emit_src・emit_dst・nvfx_fp_emit・nv40_fp_if・nv40_fp_rep)
- 源の語 (word 1・2・3 の下): bit 0〜1 = 種類 (r 0、入力 1、定数 2)、2〜7 = r の番号、9〜10 = 並びの x、11〜12 = y、13〜14 = z、15〜16 = w、17 = 符号の反転。使わない源は 0x0001c801 (入力・xyzw)。入力の番号は word 0 の bit 13〜16。
- word 0: bit 0 = 終わり、1〜6 = 先の r、7 = `o.color` の時 (先の r は 0)、8 = `.c`、9〜12 = mask (bit 9 が x、12 が w)、13〜16 = 入力の番号、17〜20 = texture の unit、24〜29 = 命令、30 = 先が無い、31 = `.sat`。`o.depth` は先の r = 1 で、`control` に 0xe を足す。
- word 1 に足す: bit 18〜20 = 条件 (番号は頂点と同じ)、21〜28 = 条件の並び (x・y・z・w の順に 2 bit)、29 = 源 0 の絶対値。条件が無い命令は 0x1c9c0000 (TR・xyzw)。word 2 に足す: bit 18 = 源 1 の絶対値、28〜30 = 結果の倍率 (0 = 1 倍、5 = 1/2)。word 3 に足す: bit 18 = 源 2 の絶対値。
- 命令: MOV 1、MUL 2、ADD 3、MAD 4、DP3 5、DP4 6、DST 7、MIN 8、MAX 9、SLT 0x0a、SGE 0x0b、SLE 0x0c、SGT 0x0d、SNE 0x0e、SEQ 0x0f、FRC 0x10、FLR 0x11、KIL 0x12、DDX 0x15・DDY 0x16 (先の mask は x・y だけ。z・w があれば誤り)、TEX 0x17、TXP 0x18、RCP 0x1a、EX2 0x1c、LG2 0x1d、TXL 0x2f、TXB 0x31。源は書いた順に源 0・1・2 (ADD も源 0・1)。
- 定数: その命令の 4 語のすぐ後ろに float の bit 列を x・y・z・w の順に 4 語。名前つきの定数は、使った所ごとに `consts` に 1 件 (`word` = その 4 語の頭の、プログラムの頭からの語の番号。同じ名が何件あってもよい)。`{…}` で直に書いた定数は `consts` に入れない。
- NV40 に無い命令は並べ直す (仮の置き場 t = max(文の全体で使った r の最大 + 1, 2)。r0 は `o.color`、r1.z は `o.depth` と同じ場所なので、書いた後の r0・r1 は使わない。`o.depth` の mask は z を含める。r31 まで使っていたら誤り):
  - `RSQ d, a` → `LG2 t.x, |a.x|` (結果の倍率 1/2) ; `EX2 d, -t.x`
  - `LRP d, a, b, c` → `MAD t, -a, c, c` ; `MAD d, a, b, t`
  - `POW d, a, b` → `LG2 t.x, a.x` ; `MUL t.x, t.x, b.x` ; `EX2 d, t.x`
  - `NRM d, a` → `DP3 t.x, a, a` ; `LG2 t.x, |t.x|` (倍率 1/2) ; `EX2 t.x, -t.x` ; `MUL d, a, t.x`
  - `KIL 源` → `MOV.c (先なし), 源` ; `KIL (LT)`
- `IF 源` → `MOV.c (先なし), 源` の後に 4 語: word 0 = `2 << 24 | 1 << 30 | 1 << 22`、word 1 = `5 << 18` (NE、並びは xxxx = 0)、word 2 = `1 << 31 | ELSE の先の語の番号` (ELSE が無ければ ENDIF と同じ)、word 3 = ENDIF の次の命令の語の番号。ELSE・ENDIF は語を作らない。
- `REP n` → 4 語: word 0 = `4 << 24 | 1 << 30 | 1 << 22`、word 1 = 0x1c9c0000 (M `nv40_fp_rep`)、word 2 = `1 << 31 | n << 2 | n << 10 | n << 19`、word 3 = ENDREP の次の命令の先頭の語の番号。末尾の命令に定数があればその 4 語も飛ばす。X1b で確かめる。
- 語の番号はプログラムの頭から数える (面の中の位置には寄らない)。
- 終わり: 最後の命令の word 0 に bit 0、その後ろに `00000001 00000000 00000000 00000000` の 4 語を足す。
- `in_mask` = 読んだ入力の bit (col0 0、col1 1、fog 4、tex n は 14 + n。pos・face は bit なし)。`out_mask` = bit 0 (`o.color` を書いた)・bit 1 (`o.depth`)。`control` = `max(使った r の最大 + 1, 2) << 24` | (KIL があれば 0x80) | (`o.depth` を書けば 0xe)。`words` は 4〜16384。
- **面の中の並び**: fragment の語は 1 語ずつ `g3d_le32` で書く (面の中身は LE、1 冊目 §2)。

#### 定数の書き直し (L4b)
`g3d_fp_constant(d, id, name, v)`: `id` が fragment のプログラムでなければ INVAL。`name` (15 文字まで比べる) と同じ名の件が 1 つも無ければ INVAL。その物の `used` が 1 (今の枠を、開いている束か前に出した束が指している) なら、次の枠 (`slot + 1`。16 なら `g3d_flush` して 0 に戻る) へ `code` の全部を書き写して `slot` を進め、`used` = 0 にする。それから同じ名の件の全部について、枠の中の `word` から 4 語を書き (`code` の写しも直す)、fragment の影がこの番号なら束に 36 を足し直して `used` = 1。面は書く前に lock する (その面を指す前の束の fence を lock が待つ)。unlock は `g3d_flush` の時。

#### 受け渡し (L4a が L/g3d_int.h に置く。`g3d_asm_parse` は [GFX3D_STUBS](GFX3D_STUBS.md) の 120)
```c
struct g3d_asm_src { unsigned long kind /* 0 無し 1 r 2 入力 3 定数 4 texture の unit 5 飛び先 */, index,
    swz /* 2 bit × 4。x が下 */, neg, abs; float imm[4]; const char *symbol; int name /* 名前つき定数の番号。直の定数と頂点は −1 */; };
struct g3d_asm_insn { char op[8]; unsigned long sat, cc_update, cond /* 無ければ 7 */, cond_swz,
    dst_kind /* 0 無し 1 r 2 出力 */, dst_index, mask /* bit 0 = x */, nsrc, line; struct g3d_asm_src src[3]; };
```
`g3d_asm_parse` は 1 行ずつ読んで `emit` を呼ぶ。`!名前 = {…}` は中で表に控え、使われた所で `imm`・`symbol` (名の文字列、emit の間だけ)・`name` を入れて渡す。`IF`・`ELSE`・`ENDIF`・`REP`・`ENDREP`・`名前:` も `op` に入れて渡す (語にするのは `emit` の側)。飛び先は `index` に札の番号を入れ、番地に直すのは `g3d_asm_vp` (全部を読んだ後に埋める)。`emit` が 0 以外を返したら、その番号と行を返して止まる。命令の名がその段に無い時は、`emit` が INVAL を返す。

### 7.4 見本と診断 (L5g・L5)

#### 窓へ出すための 2 本 (段 L5g。L5 の前)
- U/transfer.c・os32_gfx2_draw.h: `int gfx2_draw_copy_sid(GXSurface *d, GXRect dr, unsigned long sid, GXRect sr);`
  KAPI で作った面 `sid` (同じ持ち主・`d` と同じ形式) から GX の面へ写す。`gx_surface_live(d)` → `GX_CALL(d->gx, surface_desc, sid, &desc)` → 中だけの `GXSurface view = {.gx = d->gx, .desc = desc}` を作って `gfx2_draw_copy(d, dr, &view, sr, NULL)` → 0 なら `gfx2_draw_flush(d->gx)` (積んだ op が view を指したまま残らないように)。戻りは最初の 0 以外。
- libos32gui: `int os32gui_surface_copy_sid(u32 surface, int x, int y, unsigned long sid);` (os32_gui_client.h。口の表の末尾 125 番、`SHLIB_NFUNC` 126、`GUI_PROTO_VERSION` は 3 のまま。sdk/gui/stub.c と sdk/rust/os32api/src/gui/stub.rs に 1 本ずつ。PowerMac の C のアプリは libos32gui の静的な版を結ぶので、shlib.rs の関数がそのまま使われる)。
  `sid` の面の全体を窓の面の (x, y) へ写す。大きさは `gfx2_surface_desc(sid)` の w・h。切る範囲と損傷の申告は `os32gui_fill_rect` と同じ道を通す (写した矩形を issued にするので、アプリは `os32gui_commit` だけでよい)。面の形式が窓の面と違えば INVAL。成功は 0、失敗は GUI の負の番号。

#### `g3ddemo` (userland/cmds/g3ddemo.c。C)
- 引数: `g3ddemo [-t] [-p]`。ほかは使い方を出して 2。
- 組み方: build/apps.mk に `APP_GRP_g3ddemo = $(DIAG_GUI) $(LIBDIR)/libos32g3d.a $(GFX2_OBJ) $(LIBMATH_OBJ)`、`APP_MSG_NAMES` に `g3ddemo`。build/app.conf に 1 行 (4 列目は無し = 全画面 GFX の宣言を持たない)。userland/deploy.yaml に `/bin/g3ddemo.bin`。
- **窓か全画面か**: `os32gui_shlib_init(api)` と `os32gui_client_init()` が両方 0 以上なら窓 (GUI の端末から打った時)。違えば全画面 (文字の画面のシェルから打った時)。
  - 窓: 有効な adapter を `gfxdiag` の `run` と同じ探し方で見つけ、`gfx2_draw_attach(a, &g)`。窓は `GuiWinSpec {.rect = {100, 80, 260, 214}, .flags = GUI_WF_DEFAULT, .title = "g3ddemo"}` (中は 256 × 192)。`g3d_open(g, 256, 192, want, &d)`。1 枚ごとに `os32gui_wait(1)` → `os32gui_poll` (QUIT・CLOSE・ESC のキー (scan 0x00) で終わる) → 描く → `g3d_frame(d, &sid)` → `os32gui_surface_copy_sid(os32gui_window_surface(id), 0, 0, sid)` → `os32gui_commit(id)`。
  - 全画面: `gfx2_draw_enter(0, &g)`、`gfx2_draw_screen_info` の w・h で `g3d_open(g, w, h, want, &d)`。1 枚ごとに描く → `g3d_present(d, 0, 0)` → `api->kbd_trygetkey()` が 0x1b なら終わる → `api->sys_yield()`。
  - `want` は `-p` なら `G3D_ROUTE_PROGRAM`、無ければ `G3D_ROUTE_AUTO`。
- **絵**: 1 辺 2 の立方体 (頂点 24・index 36。面ごとに法線、外から見て反時計回り)。texture は 64 × 64 の RGB565、8 × 8 の市松 (0xffff と 0x4410) をその場で作り、`g3d_mipmaps` (0 以外なら 35 の `mip` を 0 にして続ける)。状態: 33 = `{flags = GFX2_RS_SPECULAR | GFX2_RS_FRONT_CCW, cull = 2}`、40 = `{flags = 3, zfunc = GFX2_CMP_LESS}`、35 = `{unit 0, sid, min 1, mag 1, mip 1, env 0}`。光 1 つ: kind 0、pos (0.5, 0.7, 1.0)、color (1, 1, 1)、ambient (0.25, 0.25, 0.25)。材質: ambient・diffuse 1、specular (0.5, 0.5, 0.5)、power 16。投影: 縦の画角 60 度、near 1、far 10 (`m[0][0] = 1.7320508 × h / w`、`m[1][1] = 1.7320508`、`m[2][2] = −10/9`、`m[2][3] = −10/9`、`m[3][2] = −1`、ほかは 0)。model-view = (0, 0, −4) への移動 × y 軸の回転 a × x 軸の回転 a/2。a は 1 枚ごとに 1 回転の 1/256 進める (時刻でなく枚数。sin・cos は libos32math の整数の表を float に直す)。1 枚 = `g3d_clear(d, GFX2_CLEAR_DEPTH | 0x70, 0x00202040, 1.0f, 0)` → `g3d_matrix` → `g3d_draw(d, GFX2_PRIM_TRIANGLES, …)`。
- `-p`: 頂点のプログラム (固定の頂点と同じ 5 行: `MOV o.pos.xyz, in.pos` / `RCP o.pos.w, in.pos.w` (装置は w を読む。GFX3D_GEFORCE §4.5) / `MOV o.col0, in.col0` / `MOV o.col1, in.col1` / `MOV o.tex0.xy, in.tex0`) と fragment のプログラム (`!tint = {1, 1, 1, 1}` / `TEX r1, in.tex0, tex2D 0` / `MUL r1, r1, in.col0` / `ADD.sat r1.xyz, r1, in.col1` / `MUL o.color, r1, tint`) を `g3d_asm` → `g3d_program` → `g3d_state` (36) で使い、1 枚ごとに `g3d_fp_constant(d, id, "tint", v)` で色を揺らす。`g3d_open`・`g3d_asm`・`g3d_program` のどれかが NOSYS なら `この装置では使えません` で 1。
- 窓では自分の PAINT がある時だけ 1 枚描き、各 PAINT の矩形でクリップして写し、commit する。次の 1 枚が要れば INVALIDATE で窓の中の全面を求める。`-t` も写した枚数だけを数える。
- `-t`: 100 枚を続けて描いて終わる。窓の時は毎周 `os32gui_wait` を通り、枠・ほかの窓・閉じる操作を動かす (描き直しの依頼が残っているので、待たずに戻る)。時間にはその分も入る。画面を閉じた後に 1 行。
- **文言** (LIBMSG。assets/i18n/ja.po・en.po の `app:g3ddemo`。hexdump と同じ結び方):

| id | ja | en |
|---|---|---|
| no_cpu | `この CPU では 3D は使えません\n` | `3D is not available on this CPU\n` |
| no_device | `この装置では使えません\n` | `not available on this device\n` |
| usage | `使い方: g3ddemo [-t] [-p]\n` | `Usage: g3ddemo [-t] [-p]\n` |
| failed | `g3ddemo: %s に失敗しました (%d)\n` | `g3ddemo: %s failed (%d)\n` |
| timing | `g3ddemo: 100 枚 %lu ms route=%s\n` | `g3ddemo: 100 frames %lu ms route=%s\n` |

  `-p` なしで `g3d_open` が NOSYS → no_cpu で 1。ほかの失敗は failed (`%s` は `open`・`window`・`texture`・`draw`・`present` のどれか) で 1。ESC・閉じるは 0。ms は `(tick の差) × 1000 / OS32_TICK_HZ`。route は `cpu`・`fixed`・`program`。
- 片付けの順: `g3d_close` → (窓) `os32gui_win_destroy` → `gfx2_draw_close`。

#### `gfxdiag 3d` (userland/system/gfxdiag.c。`reserved_3d` を置き換える。build/apps.mk の `APP_GRP_gfxdiag` に `$(LIBDIR)/libos32g3d.a`)
1. `g3d_open(g, 64, 64, G3D_ROUTE_AUTO, &d)`。NOSYS なら `gfxdiag 3d NOSYS` を出して 1。
2. `g3d_info` → `gfxdiag 3d driver=<名> route=<cpu|fixed|program> tex=<caps.max_tex_stages>x<caps.max_tex_w>`。
3. `g3d_state` で 40 = `{flags = 3, zfunc = GFX2_CMP_LESS}` (既定は深度の比べが切)。
4. `g3d_clear(d, GFX2_CLEAR_DEPTH | 0x70, 0x00204060, 1.0f, 0)`。
5. `g3d_draw_tlv(d, GFX2_PRIM_TRIANGLES, …)` を 2 回: (8, 8)(56, 8)(8, 56)、rhw 1、spec 0xff000000 で、1 回目は z 0.5・色 0xffff0000、2 回目は z 0.75・色 0xff00ff00。
6. `g3d_read` で (16, 16) と (60, 60) を 1 画素ずつ読み、0x00ff0000・0x00204060 と下 24 bit を成分ごとに比べる (差は 8 まで)。違えば `gfxdiag 3d FAIL (16,16) want=00ff0000 got=<6 桁>` で 1。
7. `g3d_close`。ここまでの 0 以外は `gfxdiag 3d FAIL rc=<n>` の行で、立体の行は 1 つも出さない。
8. ここまで通り `g3d_close` も 0 の時だけ、続けて立体の場面 (下) を行う。通れば `gfxdiag 3d OK`。

**立体の場面** (swizzle と線形の VOLUME を装置が読めるか。`check_3d` は、`g3d_close` の後に次の 1〜4 を呼ぶ関数 `volume_3d(g, &caps)` の答えを返す)
1. 能力は最初の `g3d_info` の値を使う。`caps.ps_version` か `caps.vs_version` が 1 でない、または `caps.max_tex_d` < 4 なら、2 行とも `NOSYS` にして 0。CPU の道 (`max_tex_d` = 1) と Rage 128 はここに来る。
2. `g3d_open(g, 64, 64, G3D_ROUTE_PROGRAM, &d)`。0 以外はその rc で FAIL。続けて `volume_program` で下の 2 つのプログラムを 1 回だけ入れる (2 つの形式で共通)。
3. 形式 ARGB8888、RGBA16F の順に `volume_format`。1 つ目が違っても 2 つ目を見る。最初の 0 以外を rc にする。
4. `g3d_close`。

出る行 (両機種で同じ文。driver の行の後、終わりの OK/FAIL の前。`main` は driver の行の後で `volume_line[0]`・`[1]` を空でなければ出す)。RGBA16F は名が `rgba16f`。

| 時 | 行 | 終了 |
|---|---|---|
| 全画素が合う | `gfxdiag 3d volume argb8888 OK` | 0 |
| 装置に無い (手順 1、`g3d_texture` が NOSYS) | `gfxdiag 3d volume argb8888 NOSYS` | 0 (FAIL にしない) |
| 画素が違う | `gfxdiag 3d volume argb8888 FAIL L1(3,1,0) want=0055ff got=ff0000` の形。括弧は texel の (x,y,z)。最初の 1 つだけ | 1 |
| ほかの失敗 | 行は出さず、`gfxdiag 3d FAIL rc=<n>` | 1 |

- **面**: 8 × 4 × 4、2 段 (段 1 は 4 × 2 × 2)、用途 TEXTURE、1 標本。ARGB8888 は swizzle、RGBA16F は線形になる (3g §4.8)。段 1 を見るのは、段の off と、辺の比が変わった段の桁を見るため。
- **色** (0〜255。R は x、G は y、B は z だけで決まる)。同じ成分の隣の値は 36 以上離れる。565 の描き先での丸めの差は計算で 6 までなので、差 8 で見分けられる。段 1 の代わりに段 0 を読むと R が必ず 59 以上ずれる。

| 段 | R | G | B |
|---|---|---|---|
| 0 | 36x | 85y | 85z |
| 1 | 255 − 85x | 255 − 170y | 255 − 170z |

- **描き方**: 四角を 6 枚、TRISTRIP で 1 枚ずつ。段 l・枚 z の四角は左上 (4 + 12z, 4 + 8l)、大きさは段の幅 × 高さ (1 画素 = 1 texel。LOD は段 0 の四角で 0、段 1 の四角で 1 になる)。s・t は 0〜1、頂点の z = (z + 0.5) ÷ 段の枚数、rhw = 1。深度の比べは切 (既定)、裏表も既定。texture は最近傍、`mip` = 1。
- 33 を渡さないので `scale[0]` = 0 = 頂点は画面の座標と rhw (0x1e94 = 0x103)。

```c
static char volume_line[2][96];

static u32 volume_color(int l, int x, int y, int z)
{
    u32 r = l ? 255 - 85*x : 36*x, g = l ? 255 - 170*y : 85*y, b = l ? 255 - 170*z : 85*z;
    return r << 16 | g << 8 | b;
}

static u16 half(u32 v)                     /* v / 255 の半精度 */
{
    float f = v / 255.0f;
    u32 bits;
    memcpy(&bits, &f, sizeof(bits));
    return v ? (bits >> 13) - (112u << 10) : 0;
}

static int volume_program(G3D *d, u32 stage, const char *text)
{
    u32 code[16], n = 0, id;
    GFX2_3dProgram p;
    int rc = g3d_asm(stage, text, &p, code, 16, NULL, &n);
    if (!rc) rc = g3d_program(d, &p, code, NULL, 0, &id);
    if (rc) return rc;
    p.h.bytes = offsetof(GFX2_3dProgram, code);
    p.sid = id;
    return g3d_state(d, &p.h);
}

static int volume_format(G3D *d, int f)
{
    static const char names[][9] = {"argb8888", "rgba16f"};
    GFX2_SurfaceSpec spec = {.w=8,.h=4,.d=4,.fmt=f ? GFX2_FMT_RGBA16F : GFX2_FMT_ARGB8888,
                             .usage=GFX2_USE_TEXTURE,.shape=GFX2_SHAPE_VOLUME,.levels=2,.samples=1};
    u32 id;
    int rc = g3d_texture(d, &spec, &id);
    if (rc == OS32_ERR_NOSYS) {
        snprintf(volume_line[f], sizeof(volume_line[f]), "gfxdiag 3d volume %s NOSYS\n", names[f]);
        return 0;
    }
    if (rc) return rc;
    for (int l = 0; !rc && l < 2; ++l)
        for (int z = 0; !rc && z < 4 >> l; ++z) {
            u32 px[4*8*2];
            u16 *h = (u16 *)px;
            int w = 8 >> l;
            for (int y = 0; y < 4 >> l; ++y)
                for (int x = 0; x < w; ++x) {
                    u32 c = volume_color(l, x, y, z), i = y*w + x;
                    if (!f) { px[i] = 0xff000000 | c; continue; }
                    h[4*i] = half(c >> 16);
                    h[4*i+1] = half((c >> 8) & 255);
                    h[4*i+2] = half(c & 255);
                    h[4*i+3] = half(255);
                }
            rc = g3d_upload(d, id, l, 0, z, px, w * (f ? 8 : 4));
        }
    GFX2_3dTexture tx = {.h={GFX2_EXT_3D_TEXTURE,sizeof(tx)}, .sid=id, .mip=1,
                         .wrap_s=2, .wrap_t=2, .wrap_r=2};
    if (!rc) rc = g3d_state(d, &tx.h);
    if (!rc) rc = g3d_clear(d, 0x70, 0x00204060, 1.0f, 0);
    for (int l = 0; !rc && l < 2; ++l)
        for (int z = 0; !rc && z < 4 >> l; ++z) {
            G3D_TLV v[4] = {0};
            for (int i = 0; i < 4; ++i) {
                v[i].s = i & 1;
                v[i].t = i >> 1;
                v[i].x = 4 + 12*z + (i & 1) * (8 >> l);
                v[i].y = 4 + 8*l + (i >> 1) * (4 >> l);
                v[i].z = (z + 0.5f) / (4 >> l);
                v[i].rhw = 1;
            }
            rc = g3d_draw_tlv(d, GFX2_PRIM_TRISTRIP, v, 4, NULL, 0);
        }
    for (int l = 0; !rc && l < 2; ++l)
        for (int z = 0; !rc && z < 4 >> l; ++z) {
            u32 got[32];
            int w = 8 >> l, h = 4 >> l;
            rc = g3d_read(d, 4 + 12*z, 4 + 8*l, w, h, got);
            for (int i = 0; !rc && i < w*h; ++i) {
                u32 want = volume_color(l, i % w, i / w, z);
                for (int k = 0; !rc && k < 24; k += 8) {
                    int diff = (int)((got[i] >> k) & 255) - (int)((want >> k) & 255);
                    if (diff >= -8 && diff <= 8) continue;
                    snprintf(volume_line[f], sizeof(volume_line[f]),
                             "gfxdiag 3d volume %s FAIL L%d(%d,%d,%d) want=%06lx got=%06lx\n",
                             names[f], l, i % w, i / w, z, want, got[i] & 0xffffff);
                    rc = 1;
                }
            }
        }
    if (!rc) snprintf(volume_line[f], sizeof(volume_line[f]), "gfxdiag 3d volume %s OK\n", names[f]);
    int end = g3d_free(d, id);
    return rc ? rc : end;
}
```

プログラム:

```
頂点 (stage 1):   MOV o.pos, in.pos
                  MOV o.tex0.xy, in.tex0
                  MOV o.tex0.z, in.pos.z
fragment (stage 0): TEX r1, in.tex0, tex3D 0
                    MOV o.color, r1
```

- `#include <stddef.h>` を足す。半精度の番地と高さが同じ名 `h` で別の塊にある。実装者は綴りを整えてよいが、大きさ・色・位置・文は変えない。
- 変える関数: `check_3d`・`main` と、新しい static の `volume_color`・`half`・`volume_program`・`volume_format`・`volume_3d` (見積もり +95 行)。カードの側は 3g §4.8。

実機で見る事は 2 つ (X1b):
1. `gfxdiag 3d` → driver の行、`gfxdiag 3d volume argb8888 OK`、`gfxdiag 3d volume rgba16f OK`、`gfxdiag 3d OK`。
2. `g3ddemo` の市松が今までどおり (2D の swizzle と mip の回帰)。

| 出方 | 意味と次 |
|---|---|
| argb8888 が FAIL | swizzle の桁か、CPU で書いた後の見え方。got の成分で分ける: R は x、G は y、B は z |
| rgba16f だけ FAIL | 線形の立体か、浮動小数点の texture。R と B が入れ替わっただけなら `formats` の並びの値 (0xaae4) |
| 両方 FAIL で値が全部同じ | 立体の並びより前 (プログラム・r の座標) を疑う |

道 6 のうちこの場面で通るのは GART → 立体だけ。立体が元の COPY と VRAM どうしは、同じ `copy_cpu` の式を通るがこの場面では動かさない (3g §4.13)。

#### `gfxdiag dev` (同じファイル。使い方の行と受ける語に `dev` を足す)
有効な adapter に `GFX2_Prop {h = {GFX2_EXT_PROP, sizeof}, head 0, item, set 0, value 0, out = 値を受ける番地}` を item 1・2・3・4・5・8 の順に `api->gfx2_extended(a, gen, &p.h)` で聞き、5 行を出す。NOSYS の物は `-`。0 と NOSYS 以外が返ったら今の `gfxdiag dev FAIL rc=<n>` で 1。
```
gfxdiag dev temp=<度>.<1 桁>C        (1/1000 度を 0 の向きへ切る)
gfxdiag dev fan=<n>%
gfxdiag dev clock=<core>/<mem>kHz    (片方だけ無ければその側が -)
gfxdiag dev volt=<n>uV
gfxdiag dev level=<n>
gfxdiag dev OK
```

### 7.5 全画面の口と端子 (L6、U/draw_display.c・context.c・surface.c・modekey.c、gfxmodes.c)

`struct GX` に足す欄: `u32 flip_home; u32 vbl[2]; u8 vbl_ok[2]; u32 gamma_set, dpms_set; GXSurface *second; u32 second_sid;`。5 本とも先頭は `gx_live(g)`。「持ち主だけ」= `gx_exclusive(g)` なら BUSY、`g->kind != GX_OWNER` なら BUSY。

- **flip できる面**: `#define GX_USAGE_SCANOUT 2u`。`gfx2_draw_create` は usage 2 の時、`g->owner->screen` が無い・w・h・fmt が画面の面と違うなら INVAL、`surface_create(a, w, h, fmt, GFX2_POOL_VRAM, GFX2_USE_RENDER2D | GFX2_USE_SCANOUT, &sid)` の戻りをそのまま返す (SYSMEM へは落とさない)。
- **`gfx2_draw_scroll(GX *g, int top)`** は全画面の持ち主が使う。表示の r 行目は面の `(top + r) % 高さ` 行目で、描画座標は変わらない。見せたい絵は先に present する。動画と SW カーソルはスクロールと併用できず BUSY になる。HW カーソルは画面上の位置を保つ。行 0 はスクロールを続け、`GFX2_DRAW_SCROLL_OFF` は解除する。mode の変更では新しい走査面を取る前に解除する。詳しくは [縦スクロールの設計](SCROLL_DESIGN.md) §2〜4 を参照。
- **`gfx2_draw_flip(GX *g, GXSurface *next)`**: 持ち主だけ。`next` があれば `gx_surface_live(next)`、`next->gx->owner != g` は INVAL。`gx_sync(g)`。`flip_home` が 0 なら `flip_home = g->head.scanout_sid`。`GX_CALL(g, flip, g->a, g->head.head, next の sid, GFX2_FLIP_VBLANK, 1000)`。AGAIN は 0 として返す。BUSY は `gfx2_draw_vblank(g, g->head.head)` を 1 回呼んでもう 1 回だけ試す。この呼び出しで `flip_home` を入れて失敗したら 0 に戻す。面の用途・大きさはカーネルの `gfx2_flip` が見る。
  `next` = NULL: `flip_home` が 0 なら 0。違えば `flip_home` へ同じ形で flip → `gfx2_draw_vblank` を 1 回 → `flip_home = 0` → `gfx2_draw_present(g, NULL)` (H4: 切り替えの後は裏の全体が dirty)。
  `gfx2_draw_close` は、`flip_home` があれば先に `gfx2_draw_flip(g, NULL)` を呼ぶ (失敗は捨てる)。
- **`gfx2_draw_vblank(GX *g, unsigned long head)`**: `head` ≥ 2 は INVAL。`GX_CALL(g, vblank_wait, g->a, head, g->vbl[head], 1000, &seen)`、0 なら `g->vbl[head] = seen`。その head で最初の 1 回 (`vbl_ok` = 0) は、続けてもう 1 回呼ぶ (1 回目は今の番号を知るだけ)。戻りはカーネルの番号のまま (帰線の無い装置は NOSYS)。持ち主でなくてよい。
- **`gfx2_draw_gamma(GX *g, unsigned long head, const unsigned short *rgb768)`**: 持ち主だけ。`rgb768` が NULL は INVAL。表は R 256 個・G 256 個・B 256 個、値は 0〜65535。`GX_CALL(g, gamma, …)`。0 なら `gamma_set |= 1 << head`。`gfx2_draw_close` は、印のある head に直線の表 (`i × 257`) を書いてから閉じる。
- **`gfx2_draw_dpms(GX *g, unsigned long head, unsigned long state)`**: 持ち主だけ。`state` > 3 は INVAL。`GX_CALL(g, dpms, …)`。0 なら `dpms_set` のその head の bit を、state が 0 以外で立て、0 で消す。`gfx2_draw_close` は、印のある head を `GFX2_DPMS_ON` にしてから閉じる。
- **`gfx2_draw_head(GX *g, unsigned long head, unsigned long conn_mask, unsigned long mode, GXSurface **screen)`** (引数に `conn_mask` を足す): 持ち主だけ。`screen` が NULL・`conn_mask` = 0・`mode` = 0 は INVAL。adapter の世代が違えば、今の `gfx2_draw_mode` と同じに STALE で閉じる。
  - `head` が今の画面の head (`g->head.head`) の時: 今の `gfx2_draw_mode` の中身を `static int mode_apply(GX *g, u32 conn_mask, u32 id)` に出し、`mode_set` に渡す端子を引数にする。`gfx2_draw_mode(g, id)` は `mode_apply(g, 今の head の connector_mask, id)`。`gfx2_draw_head` は `mode_apply(g, conn_mask, mode)` の後に `gfx2_draw_screen(g, screen)`。
  - ほかの head (2 つ目の画面): `head` が `caps.heads` 以上は INVAL。その head の表から `mode` を探し (今の `find_mode`)、`m.conn_mask` があって `conn_mask` と重ならなければ INVAL、`m.reserved` が 0 (固定の装置の行) なら NOSYS。`gx_quiesce(g)` → `surface_create(a, m.w, m.h, m.fmt, m.reserved, GFX2_USE_SCANOUT, &sid)` → `mode_set(a, head, conn_mask, mode, sid)` (失敗したら面を消して返す)。面の記録は `g->second` に 1 つ (`screen` = 0、`g->surfaces` につなぐ)。もう開いていれば、新しい面で `mode_set` が通った後に前の sid を消し、同じ記録の `desc` を入れ替える。**2 つ目の画面は裏を持たない**: この面へ描いた物がそのまま出る (`gfx2_draw_present` は 1 つ目だけ)。アプリはこの面を `gfx2_draw_free` しない。消えるのは `gfx2_draw_close` の時 (持ち主の返却で H4 が head を止める。アプリから 2 つ目だけを止める口は作らない — 公開の `gfx2_mode_set` は `conn_mask` 0 を受けない)。
- **端子の欄**: `typedef struct { unsigned short w, h, bpp, hz; unsigned char head, conn, zero[2]; } GFX2_ModeWant;` (12 B。`head`・`conn` は 0 = 今の head・今つながっている端子、1 以上 = 番号 + 1)。`gfx2_draw_mode_pick` は、`head` があれば `GX_CALL(g, head_info, g->a, head − 1, &head)` の表を引き、行を残す条件の端子を `conn ? 1u << (conn − 1) : head.connector_mask` にする。ほかは今のまま。Rust の側にこの型の写しがあれば同じ 12 B にする。
- **gfxmode (gfxmodes.c)**。使い方の行:
  `Usage: gfxmode list [bpp] [on <n>] | monitor [<h-h> <v-v> <MHz>|none] | test <bpp>|<WxH> [bpp] [Hz] [on <n>] | set <bpp>|<WxH> [bpp] [Hz]|default | second <n> <WxH> [bpp] [Hz] | vblank | gamma <r> <g> <b> | dpms standby|suspend|off`
  - `monitor` の各行の頭に端子の番号を 1 桁足す (`0* VGA    …`)。`<n>` はこの番号。
  - `list … on <n>`: 端子 n で使える行だけを出す。`test … on <n>`: `gfx2_draw_mode_pick` に `conn = n + 1` を渡して選び、`gfx2_draw_head(g, 0, 1u << n, id, &s)` で端子ごと切り替えて今の絵を出す。終わりは今の `test` と同じ (閉じると元の端子と mode に戻る)。`set` は端子を保存しない (起動の時の端子は Gd が DVI → アナログ → TV の順で選ぶ)。
  - `second <n> <WxH> [bpp] [Hz]`: `head = 2`・`conn = n + 1` で選び、`gfx2_draw_head(g, 1, 1u << n, id, &s)`、`pattern` を `s` に描き (`pattern` に面の引数を足す)、キーか 10 秒で閉じる。選べない時は今の `test` と同じ行、ほかの失敗は `gfxmode: second screen failed (<rc>)`。
  - `vblank`: `gfx2_draw_vblank(g, 0)` を 1 秒 (`OS32_TICK_HZ` tick) の間くり返して数え、閉じてから `gfxmode: <n> vblanks per second`。NOSYS は `gfxmode: vblank is not available on this device`。
  - `gamma <r> <g> <b>` (各 0〜100): 今の画面が 8 bit 以下なら 32 bit、無ければ 16 bit に替え、模様を描いて表示してから表 `i × 257 × 値 / 100` を `gfx2_draw_gamma(g, 0, …)`、キーか 10 秒で閉じる (閉じると直線に戻る)。失敗は `gfxmode: gamma failed (<rc>)`。
  - `dpms standby|suspend|off`: `gfx2_draw_dpms(g, 0, 1〜3)`、キーか 10 秒で閉じる (閉じると点く)。失敗は `gfxmode: dpms failed (<rc>)`。
  - どれも引数の誤りは使い方の行で 2、失敗は 1、ほかは 0。docs/07_shell.md の gfxmode の節と docs/design/userland/system/gfxmodes.md に同じ内容を足す。
  - **シェルの側** (userland/shell/cmd_sys.c): 今は `list`・`test`・`set`・`monitor` だけを gfxmodes.bin へ渡し、引数の数も見ている。`second`・`vblank`・`gamma`・`dpms` を渡す語に足し、`list`・`test` の数の上限を `on <n>` の 2 語ぶん広げる (数の検査の本体は gfxmodes.bin の側)。

### 7.6 確かめていない事 (この冊の分)

| 段 | 事 | 今の扱い |
|---|---|---|
| L1 | `.os32_generations` の 4 語の C での定数の名、`__shlib_data_pages` などの絶対の記号を C の初期化子に書いて 2 回の link で同じ値になるか、x86 で `-fPIC` なしの C の .shlib が動くか | なる前提。だめなら `SHLIB_g3d_CFLAGS` に `$(SHLIB_SND_FLAGS)` を足す |
| L1 | `gfx2_draw_copy` が矩形を面で切るか、`gfx2_palette_get` の色の語の並び | ライブラリの側で切ってから呼ぶ。0x00RRGGBB と置いた |
| L3a・L3b | 装置の頂点の小数の bit 数、深度と混ぜの丸め、双線形の重みの bit 数 | 受入の差 8 で吸う |
| L4a | 頂点の DPH・DST・EXP・LOG・LIT の源の欄 (手本に番号だけ) | DPH・DST は源 0・1、EXP・LOG・LIT は源 2 |
| L4a | 先が r のベクトルの命令で word 3 の bit 12 を立てるか (先が出力の 2 命令は立っている) | 立てない (手本の `emit_dst` のとおり) |
| L4a | `c[n]` の 9 bit 目 (手本のヘッダは 8 bit、書き直しは 9 bit)。256 番より上が効くか | 9 bit で積む。X1b |
| L4b | IF・REP の入れ子の上限、REP の終わりの番号 (手本は「最後の命令の頭 + 4」) | 8 まで、「次の命令の頭」。定数の 4 語も飛ばす。ENDREP で終わる文も含めて X1b で確かめる |
| L4b | big endian の機械で fragment の語の byte の並び (手本は 16 bit ずつ入れ替える) | LE の 1 語で書く。PowerMac に GeForce を挿した時に見る |
| L3c | 模様の bit の向き (bit 31 が左、行は上から) が装置と合うか | X1b |
| L5g・L5 | GUI が動いていない時に、libos32gui を import した C のアプリの exec が通り、`os32gui_client_init` が負を返すか。PowerMac で shlib.rs に足した関数が静的な版に入るか | gxcur の今の形から置いた |
| L5 | WM の下の客が 43 の束と `gfx2_surface_create_ex` を出せるか | 出せる前提 (1 冊目 §4.2) |
| L6 | `gfx2_vblank_wait` の `after` の境目、flip の後に元の `scanout_sid` へ戻せるか、2 つ目の head の走査の面へ 2D の op で直に描けるか、`GFX2_ModeWant` の Rust の写しの場所 | X2 と、段の頭で `git grep` |

前提で扱わない: 2 つの文脈から同時に呼ぶ事、描いている途中に別のアプリが色表・mode を替える事、非数・無限大・`rhw` ≤ 0 の頂点、2^19 texel を超える繰り返し、番号の一周、装置の故障、前の版の .shlib、65536 個を超える頂点、GUI の中で `g3ddemo` が全画面を取る事。

手本 (§7.3): 頂点の語 = M nv40_vertprog.h・nvfx_vertprog.c (`emit_src`・`emit_dst`・`nvfx_vp_emit`)・nv30_vertprog.c、fragment の語 = M nvfx_shader.h (許諾の頭書きが無いので、番号だけを装置の値として採る)・nvfx_fragprog.c (`emit_src`・`emit_dst`・`nv40_fp_if`・`nv40_fp_rep`)・nv30_fragprog.c。
