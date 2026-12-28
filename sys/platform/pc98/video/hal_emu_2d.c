/* NP21/W halemu/abi.h・draw.cpp の同期 2D 命令。 */
#include "hal_emu.h"
#include "paging.h"
#include "kstring.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"

enum { HE_DSTKEY = 2 };

int he_2d_check(const struct gfx2_exec *ex)
{
    const GFX2_Op *o = ex->op;
    const struct gfx2_rect *r = &ex->clip;
    u32 flags = o->flags & ~GFX2_F_CLIP;
    if (ex->src && ex->src->fmt != ex->dst->fmt) return OS32_ERR_NOSYS;
    if (ex->pat && ex->pat->kind == 1 && (ex->pat->bg.x & GFX2_CX_TRANSPARENT))
        return OS32_ERR_NOSYS;
    switch (o->op) {
    case GFX2_OP_FILL:
        if (flags == GFX2_F_PAT) return 0;
        break;
    case GFX2_OP_COPY:
        if (flags == GFX2_F_PAT) return 0;
        if (flags == GFX2_F_DSTKEY && o->dkey.v == o->dkey.x) return 0;
        break;
    case GFX2_OP_STRETCH:
        if (!flags && o->src != o->dst && r->x == o->dx && r->y == o->dy &&
            r->w == o->dw && r->h == o->dh) return 0;
        break;
    case GFX2_OP_MONO:
        if (!flags && !((r->x - o->dx) & 7)) return 0;
        break;
    case GFX2_OP_ROP4:
        if (!(flags & ~GFX2_F_PAT) && !((r->x - o->dx) & 7) &&
            (r->w + 7u) / 8 * r->h <= HE_WORK && (o->src != o->dst || ex->src->pitch == ex->dst->pitch))
            return 0;
        break;
    case GFX2_OP_ALPHA:
        if (flags == GFX2_F_ALPHA_PIXEL && (o->fg.x & 255) == 255 &&
            ex->dst->fmt == GFX2_FMT_ARGB8888 && o->src != o->dst &&
            o->sw == o->dw && o->sh == o->dh) return 0;
        break;
    case GFX2_OP_LINE:
        if (!flags && (o->dx == o->sx || o->dy == o->sy)) return 0;
        break;
    }
    return OS32_ERR_NOSYS;
}

static int send_pattern(const struct gfx2_exec *ex)
{
    u32 *p = P2V(he_work_pa());
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++)
            gfx2_pattern_pixel(ex, ex->clip.x + x, ex->clip.y + y, p++);
    return he_send((struct he_cmd){.op = HE_PATTERN, .fmt = ex->dst->fmt, .src = he_work_pa()});
}

static void copy_bits(const struct gfx2_exec *ex, u32 first, u32 rows, u32 pitch)
{
    u8 *dst = P2V(he_work_pa());
    const u8 *src = ex->cpu + (ex->clip.y - ex->op->dy + first) * ex->cpu_pitch +
                    (ex->clip.x - ex->op->dx) / 8;
    for (u32 i = 0; i < rows; i++)
        kmemcpy(dst + i * pitch, src + i * ex->cpu_pitch, pitch);
}

int he_2d_emit(const struct gfx2_exec *ex)
{
    const GFX2_Op *o = ex->op;
    struct gfx2_rect r = ex->clip;
    if (o->op == GFX2_OP_LINE) {
        /* plan_actual の矩形は両端を含む。切り抜き後に残った終点だけを外す。 */
        if (o->dx == o->sx && o->dy == o->sy) return 0;
        if (o->sx >= r.x && o->sx < r.x + r.w && o->sy >= r.y && o->sy < r.y + r.h) {
            if (o->dx != o->sx) {
                r.x += o->sx < o->dx;
                r.w--;
            } else {
                r.y += o->sy < o->dy;
                r.h--;
            }
            if (!r.w || !r.h) return 0;
        }
    }
    const struct gfx2_surf *d = ex->dst;
    u32 cpp = gfx2_fmt_bytes(d->fmt);
    struct he_cmd c = {.fmt = d->fmt, .dp = d->pitch, .w = r.w, .h = r.h,
        .dst = he_surf_pa(d) + r.y * d->pitch + r.x * cpp, .arg = o->rop};
    if (ex->src) {
        c.sp = ex->src->pitch;
        c.src = he_surf_pa(ex->src) + (o->sy + r.y - o->dy) * c.sp +
                (o->sx + r.x - o->dx) * cpp;
    }
    if (ex->pat || (o->op == GFX2_OP_ROP4 && (((o->rop >> 4) ^ o->rop) & 0x0f0f))) {
        int rc = send_pattern(ex);
        if (rc) return rc;
    }
    u32 row = (c.w + 7) / 8;
    switch (o->op) {
    case GFX2_OP_FILL:
        c.src = c.dst;
        c.sp = c.dp;
        /* fall through */
    case GFX2_OP_COPY:
        c.op = HE_COPY;
        if (o->flags & GFX2_F_DSTKEY) {
            c.flags = HE_DSTKEY;
            c.bg = o->dkey.v;
        } else c.flags = HE_ROP;
        break;
    case GFX2_OP_STRETCH:
        c.op = HE_STRETCH;
        c.flags = HE_CENTER;
        c.sw = o->sw;
        c.sh = o->sh;
        break;
    case GFX2_OP_MONO:
        c.op = HE_MONO;
        c.src = he_work_pa();
        c.sp = row;
        c.fg = o->fg.v;
        c.bg = o->bg.v;
        if (o->bg.x & GFX2_CX_TRANSPARENT) c.flags = HE_TRANSPARENT;
        for (int y = 0; y < r.h; y += c.h) {
            c.h = r.h - y;
            if (c.h > HE_WORK / row) c.h = HE_WORK / row;
            copy_bits(ex, y, c.h, row);
            int rc = he_send(c);
            if (rc) return rc;
            c.dst += c.h * c.dp;
        }
        return 0;
    case GFX2_OP_ROP4:
        c.op = HE_ROP4;
        c.aux = he_work_pa();
        c.sw = row;
        copy_bits(ex, 0, c.h, row);
        break;
    case GFX2_OP_ALPHA:
        c.op = HE_ALPHA;
        break;
    case GFX2_OP_LINE:
        c.op = HE_FILL;
        c.fg = o->fg.v;
        if (o->rop != GFX2_ROP_PATCOPY) c.flags = HE_ROP;
        break;
    default: return OS32_ERR_NOSYS;
    }
    return he_send(c);
}

u32 he_2d_caps(void)
{
    return GFX2_CAP2D(GFX2_OP_STRETCH) | GFX2_CAP2D(GFX2_OP_MONO) |
           GFX2_CAP2D(GFX2_OP_ROP4) | GFX2_CAP2D(GFX2_OP_ALPHA) | GFX2_CAP2D(GFX2_OP_LINE);
}
