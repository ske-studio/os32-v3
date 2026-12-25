#include "planar_native.h"
#include "../../../hal/gfx/v2/gfx2_sw.h"
#include "kstring.h"
#include "pc98.h"

static u8 band[2][GFX_WIDTH];

int pc98_native_check(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    const GFX2_Op *op = ex->op;
    (void)ctx;
    int supported = !ex->pat &&
        ((op->op == GFX2_OP_FILL && op->rop == GFX2_ROP_PATCOPY) ||
         (op->op == GFX2_OP_COPY && ex->src == ex->dst &&
          op->sw == op->dw && op->sh == op->dh && op->rop == GFX2_ROP_SRCCOPY) ||
         op->op == GFX2_OP_MONO);
    if (!supported) {
        *how = GFX2_HOW_NOSUPPORT;
        return 0;
    }
    if (op->op != GFX2_OP_COPY && op->fg.v >= 16) return OS32_ERR_INVAL;
    if (op->op == GFX2_OP_MONO && !(op->bg.x & GFX2_CX_TRANSPARENT) &&
        op->bg.v >= 16) return OS32_ERR_INVAL;
    *how = GFX2_HOW_SW;
    return 0;
}

static void fill_planes(struct pc98_planar_ctx *ctx, struct gfx2_rect r, u8 color)
{
    int first = r.x >> 3, last = (r.x + r.w - 1) >> 3;
    u8 left = 0xffu >> (r.x & 7);
    u8 right = 0xffu << (7 - ((r.x + r.w - 1) & 7));
    for (int b = 0; b < GVRAM_PLANES; ++b) {
        u8 value = (color & (1u << b)) ? 0xff : 0;
        for (int y = r.y; y < r.y + r.h; ++y) {
            u8 *row = ctx->draw[b] + y * GFX_BPL;
            for (int x = first; x <= last; ++x) {
                u8 mask = planar_mask(x, first, last, left, right);
                row[x] = mask == 0xff ? value : (row[x] & ~mask) | (value & mask);
            }
        }
    }
}

int pc98_native_run(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed)
{
    const GFX2_Op *op = ex->op;
    const struct gfx2_rect clip = ex->clip;
    if (clip.w <= 0 || clip.h <= 0) return 0;

    int copy = op->op == GFX2_OP_COPY;
    int mono = op->op == GFX2_OP_MONO;
    int srckey = op->flags & GFX2_F_SRCKEY;
    int dstkey = op->flags & GFX2_F_DSTKEY;
    int transparent = mono && (op->bg.x & GFX2_CX_TRANSPARENT);
    int sparse = srckey || dstkey || transparent;
    if (op->op == GFX2_OP_FILL && !sparse && !ex->pat && op->rop == GFX2_ROP_PATCOPY) {
        fill_planes(ctx, clip, op->fg.v);
        changed->rect(changed->ctx, &clip);
        return 0;
    }
    if (op->op == GFX2_OP_FILL) kmemset(band[0], op->fg.v, clip.w);

    for (int j = 0; j < clip.h; j++) {
        int y = clip.y + (copy && op->dy > op->sy ? clip.h - 1 - j : j);
        struct gfx2_rect row = {clip.x, y, clip.w, 1};
        if (copy) {
            struct gfx2_rect src = {op->sx + (clip.x - op->dx), op->sy + (y - op->dy),
                                    clip.w, 1};
            pc98_native_rows(ctx, 0, &src, band[0], clip.w);
            if (dstkey) pc98_native_rows(ctx, 0, &row, band[1], clip.w);
        }
        if (mono || sparse) {
            const u8 *bits = mono ? ex->cpu + (y - op->dy) * ex->cpu_pitch : NULL;
            int start = 0;
            for (int i = 0; i <= clip.w; i++) {
                if (i < clip.w) {
                    if (mono) {
                        int bit = clip.x + i - op->dx;
                        int set = bits[bit >> 3] & (0x80u >> (bit & 7));
                        band[0][i] = set ? op->fg.v : op->bg.v;
                        if (set || !transparent) continue;
                    } else {
                        u8 s = band[0][i];
                        if ((!srckey || s < op->skey.v || s > op->skey.x) &&
                            (!dstkey || (band[1][i] >= op->dkey.v && band[1][i] <= op->dkey.x)))
                            continue;
                    }
                }
                if (sparse && i > start) {
                    struct gfx2_rect run = {clip.x + start, y, i - start, 1};
                    pc98_native_rows(ctx, 1, &run, band[0] + start, run.w);
                    changed->rect(changed->ctx, &run);
                }
                start = i + 1;
            }
        }
        if (!sparse) pc98_native_rows(ctx, 1, &row, band[0], clip.w);
    }
    if (!sparse) changed->rect(changed->ctx, &clip);
    return 0;
}
