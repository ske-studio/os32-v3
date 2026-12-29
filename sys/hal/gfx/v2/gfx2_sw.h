/* HAL v2 A0 declarations; HAL_V2_DESIGN §11. */
#ifndef GFX_V2_GFX2_SW_H
#define GFX_V2_GFX2_SW_H
#include <stdbool.h>
#include "gfx2_int.h"
#include "gfx2_fmt.h"
#include "lib/gfx2_pixel.h"

static inline bool gfx2_row_valid16(const u8 *p, u32 bytes)
{
    while (bytes >= 4) {
        u32 v;
        __builtin_memcpy(&v, p, sizeof v);
        if (v & 0xf0f0f0f0u) return false;
        p += 4;
        bytes -= 4;
    }
    for (u32 i = 0; i < bytes; ++i)
        if (p[i] >= 16) return false;
    return true;
}

struct gfx2_pattern { u32 kind; /* 0=無し 1=mono 2=色 */ u8 mono[8]; u32 color[64]; GFX2_Color fg, bg; };
enum gfx2_route { ROUTE_NONE, ROUTE_SW, ROUTE_HW, ROUTE_NATIVE, ROUTE_BAND, ROUTE_SYNC };
enum gfx2_edge { EDGE_NONE, EDGE_CPU, EDGE_ROWS, EDGE_IFC, EDGE_PCI };
struct gfx2_plan {                        /* 走査 1 が決め、走査 2 はこの値のまま実行する */
    u8 route, dense, descending;
    u8 get[3], put;                       /* gfx2_edge。0=src,1=aux,2=dst */
    u16 tile_w, tile_h;                   /* 共通の断片（dst の矩形）の最大の幅と行数。画素 */
    u32 tile_bytes[3], save_bytes[3];     /* その断片に要る役ごとの帯と、重複の退避に要る量 */
};
struct gfx2_need { u32 tile_bytes[3], save_bytes[3]; };            /* 束の全命令の欄ごとの最大 */
struct gfx2_work { u8 *tile[3], *saved[3]; };
struct gfx2_runs { void *ctx; int (*put)(void *ctx, const struct gfx2_rect *run); };
int gfx2_session_colors(struct gfx2_adapter *a, const u32 **pal, u32 *colors);
void gfx2_need_add(struct gfx2_need *n, const struct gfx2_plan *p);
int gfx2_work_reserve(const struct gfx2_need *n, struct gfx2_work *w);
void gfx2_work_free(struct gfx2_work *w);
struct gfx2_view {                    /* sw が見る面。C9 が作る */
    u8 *base; u32 pitch; u16 w, h; u8 fmt;
    const u32 *pal;                   /* INDEX8 → ARGB。C9 が gfx2_pal (§9-2) を指す */
    GfxSyncCtx *sync;                 /* 非 NULL: 行の書き・読みは gfxsync_*、base は使わない */
    i32 ox, oy;
};
static inline u8 *gfx2_view_at(const struct gfx2_view *v, i32 x, i32 y, u32 cpp)
{
    return v->base + (u32)(y - v->oy) * v->pitch + (u32)(x - v->ox) * cpp;
}

struct gfx2_ext {
    const GFX2_ExtHeader *rec;            /* カーネルに写した記録。43 の時は束の全体 */
    u32 bytes;
    const struct gfx2_ext_ref *ref; u32 nref;
};
/* 写した記録の中の sid の欄は「ref の番号 + 1」に書き換えてある。0 = 無し */
struct gfx2_exec {                    /* 走査 1 が作り、走査 2・check・emit が同じ物を見る */
    const GFX2_Op *op; struct gfx2_surf *dst, *src; struct gfx2_view dv, sv;
    struct gfx2_rect clip;            /* クリップ後の書き先 (面と CLIP の交わり) */
    const struct gfx2_pattern *pat;   /* submit.c の束の状態 */
    const u8 *cpu; u32 cpu_pitch;     /* MONO・HOSTDATA・mask の元 (ユーザーの VA、走査 1 で範囲を確かめ済み) */
    struct gfx2_plan plan;
    u32 planemask;
    const struct gfx2_caller *caller;
    const u32 *pal;
    u32 colors;
    const struct gfx2_runs *runs;
    const struct gfx2_ext *ext; /* 非 NULL の時 op は NULL。後端は ext を先に見る */
    struct gfx2_surf *work; /* DSTKEY を 3 つの写しにする時の作業の面。ほかは NULL */
    u32 how;                          /* GFX2_HOW_* */
};
/* PROP only. The backend may need the original policy or a paired value. */
struct gfx2_prop_record {
    GFX2_Prop p;
    const i32 *saved;
    u32 dirty;
    bool restoring;
};
struct gfx2_ext_exec {
    struct gfx2_exec ex;
    struct gfx2_surf *aux;
    struct gfx2_view av;
    const GFX2_ExtHeader *cmd;
};
int gfx2_dkey_check(struct gfx2_adapter *, const struct gfx2_exec *, struct gfx2_exec *);
int gfx2_dkey_run(struct gfx2_adapter *, const struct gfx2_exec *);
void gfx2_dkey_end(void);
int gfx2_emit_hw(struct gfx2_adapter *, const struct gfx2_exec *, bool batch);
int gfx2_plan_ext(struct gfx2_adapter *, const GFX2_ExtHeader *, const struct gfx2_caller *,
                  int user, struct gfx2_ext_exec *);
int gfx2_run_sync(struct gfx2_adapter *, const struct gfx2_ext_exec *, struct gfx2_work *,
                  const struct native_changes *);
u32 gfx2_surface_format(const struct gfx2_adapter *, const struct gfx2_surf *);
u32 gfx2_surface_mask(const struct gfx2_adapter *, const struct gfx2_surf *);
void gfx2_band_shape(const struct gfx2_ext_exec *, struct gfx2_plan *);
void gfx2_band_rect(const struct gfx2_ext_exec *, const struct gfx2_plan *, unsigned role,
                    const struct gfx2_rect *frag, struct gfx2_rect *out);
bool gfx2_band_next(const struct gfx2_rect *clip, const struct gfx2_plan *, u32 *index,
                    struct gfx2_rect *frag);
u32 gfx2_band_cpp(const struct gfx2_ext_exec *, unsigned role);
int gfx2_emit_sync(struct gfx2_adapter *, const struct gfx2_exec *);
int gfx2_plan_band(struct gfx2_adapter *, struct gfx2_ext_exec *);
int gfx2_plan_save_input(const struct gfx2_exec *, const struct gfx2_surf *,
                         const struct gfx2_view *, i32 x, i32 y, u32 *bytes);
int gfx2_run_composite(const struct gfx2_ext_exec *, struct gfx2_rect *);
int gfx2_plan_surface(struct gfx2_adapter *, u32 sid, u32 owner, int write,
                      struct gfx2_surf **, struct gfx2_view *);
int gfx2_prepare_actual(struct gfx2_adapter *, const GFX2_Op *, const struct gfx2_caller *,
                        int user, const struct gfx2_pattern *, struct gfx2_exec *);
int gfx2_plan_overlap(struct gfx2_exec *);
int gfx2_transfer_check(struct gfx2_adapter *, const struct gfx2_ext_exec *, unsigned role,
                        unsigned write, const struct gfx2_rect *, u32 pitch);
int gfx2_transfer_rows(struct gfx2_adapter *, const struct gfx2_ext_exec *, unsigned role,
                       unsigned write, const struct gfx2_rect *, u8 *buf, u32 pitch,
                       struct gfx2_work *);
static inline int gfx2_put_run(const struct gfx2_exec *ex, i32 x, i32 y, i32 width)
{
    if (!ex->runs || !width) return 0;
    const struct gfx2_rect run = {x, y, width, 1};
    return ex->runs->put(ex->runs->ctx, &run);
}

static inline void gfx2_fill_pixel(u8 *pixel, u32 fmt, u32 cpp, u32 value)
{
    gfx2_px_write(pixel, fmt, value);
    if (cpp == 2) __builtin_memcpy(pixel + 2, pixel, 2);
}

void gfx2_fill_row(u8 *p, i32 width, const u8 *pixel, u32 cpp);

static inline void gfx2_touch_run(struct gfx2_rect *t, i32 x, i32 y, i32 count)
{
    if (!t->h) {
        *t = (struct gfx2_rect){x, y, count, 1};
    } else {
        i32 right = t->x + t->w, bottom = t->y + t->h;
        if (x < t->x) t->x = x;
        if (y < t->y) t->y = y;
        if (x + count > right) right = x + count;
        if (y + 1 > bottom) bottom = y + 1;
        t->w = right - t->x;
        t->h = bottom - t->y;
    }
}

/* Publish a contiguous segment of a row after the pixels have been computed. */
static inline int gfx2_finish_span(const struct gfx2_exec *ex, struct gfx2_rect *t,
                                   i32 left, i32 y, i32 end, i32 count,
                                   const u8 *row, u32 cpp)
{
    if (!count) return 0;
    i32 start = end - count, x = left + start;
    if (ex->dv.sync) {
        int rc = gfxsync_write_rows(ex->dv.sync, x, y, count, 1, row + start * cpp, count * cpp);
        if (rc) return rc;
    }
    if (ex->runs) return gfx2_put_run(ex, x, y, count);
    gfx2_touch_run(t, x, y, count);
    return 0;
}

static inline int gfx2_pattern_pixel(const struct gfx2_exec *ex, i32 x, i32 y, u32 *value)
{
    if (!(ex->op->flags & GFX2_F_PAT)) {
        *value = ex->op->fg.v;
        return 1;
    }
    const struct gfx2_pattern *pat = ex->pat;
    u32 px = (u32)x & 7, py = (u32)y & 7;
    if (pat->kind == 2) *value = pat->color[py * 8 + px];
    else if (pat->mono[py] & (0x80u >> px)) *value = pat->fg.v;
    else if (pat->bg.x & GFX2_CX_TRANSPARENT) return 0;
    else *value = pat->bg.v;
    return 1;
}

static inline int gfx2_pack_dst(const struct gfx2_exec *ex, u32 argb, u32 *raw)
{
    if (ex->dv.fmt != GFX2_FMT_INDEX8) return gfx2_from_argb(ex->dv.fmt, argb, raw);
    *raw = gfx2_px_quantize(argb, ex->pal, ex->colors);
    return 0;
}

/* PLANAR4 and INDEX8 share byte rows but have different index widths. */
static inline bool gfx2_same_format(const struct gfx2_exec *ex)
{
    return ex->sv.fmt == ex->dv.fmt &&
           (ex->plan.route != ROUTE_BAND || ex->src->fmt == ex->dst->fmt);
}

static inline int gfx2_convert_src(const struct gfx2_exec *ex, u32 src, u32 *raw)
{
    if (gfx2_same_format(ex)) {
        *raw = src;
        return 0;
    }
    return gfx2_pack_dst(ex, gfx2_to_argb(ex->sv.fmt, src, ex->sv.pal), raw);
}

typedef int (*gfx2_sw_fn)(const struct gfx2_exec *, struct gfx2_rect *touched);  /* 0/INVAL。touched は書いた外接 */
int gfx2_sw_fill(const struct gfx2_exec *, struct gfx2_rect *touched);      /* S1 */
int gfx2_sw_copy(const struct gfx2_exec *, struct gfx2_rect *touched);      /* S2 */
int gfx2_sw_rop(const struct gfx2_exec *, struct gfx2_rect *touched);       /* S3 */
int gfx2_sw_rop_rows(const struct gfx2_exec *, struct gfx2_rect *touched, bool masked);
int gfx2_sw_rop4(const struct gfx2_exec *, struct gfx2_rect *touched);      /* S4 */
int gfx2_sw_mono(const struct gfx2_exec *, struct gfx2_rect *touched);      /* S5 */
int gfx2_sw_hostdata(const struct gfx2_exec *, struct gfx2_rect *touched);  /* S6 */
int gfx2_sw_readback(const struct gfx2_exec *, u8 *kbuf);                   /* S7 (表に載せず C9 が直に呼ぶ) */
int gfx2_sw_stretch(const struct gfx2_exec *, struct gfx2_rect *touched);   /* S8 */
int gfx2_sw_ckey(const struct gfx2_exec *, struct gfx2_rect *touched);      /* S9 */
int gfx2_sw_alpha(const struct gfx2_exec *, struct gfx2_rect *touched);     /* S10 */
int gfx2_sw_line_masked(const struct gfx2_exec *, struct gfx2_rect *, u32 mask);
int gfx2_run_masked(const struct gfx2_exec *, struct gfx2_rect *);
int gfx2_snapshot(struct gfx2_view *, const struct gfx2_rect *, u8 *saved);
int gfx2_sw_line(const struct gfx2_exec *, struct gfx2_rect *touched);      /* S11 */
gfx2_sw_fn gfx2_sw_select(const struct gfx2_exec *);
extern const gfx2_sw_fn gfx2_sw_table[GFX2_OP_MAX + 1];   /* 実体は C9 (submit.c)。CKEY 付きの COPY は sw_ckey */
#define GFX2_SW_ROW_BYTES 16384u                          /* sync の面の行の作業 (I2 の追記) */
extern u8 gfx2_sw_rowbuf[2][GFX2_SW_ROW_BYTES];       /* S* が共有。実体は sw_table.c */

#endif
