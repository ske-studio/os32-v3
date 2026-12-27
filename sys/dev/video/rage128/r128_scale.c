/* RAGE128_DRV_DESIGN §8.9, KDrive R128DisplayVideo / R128BlendOp. */
#include "r128_send.h"
#include "r128_reg.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"
#include "os32_gfx2_ext2d.h"
#include "os32_gfx2_video.h"

struct scale {
    const struct gfx2_surf *src, *dst;
    struct gfx2_rect from, to;
    u32 fmt, rule;
    bool filter;
};

static u32 source_type(u32 fmt)
{
    if (fmt == GFX2_FMT_YUY2) return 11;
    if (fmt == GFX2_FMT_UYVY) return 12;
    return r128_datatype(fmt);
}

static bool aligned(const struct gfx2_surf *s, u32 fmt)
{
    return s && s->pool == GFX2_POOL_VRAM && !(s->gpu_off & 31) &&
           !(s->pitch % (8 * r128_cpp(fmt)));
}

static bool alpha(u32 fmt)
{
    return fmt == GFX2_FMT_ARGB8888 || fmt == GFX2_FMT_ARGB1555;
}

static int scale(const struct scale *s, struct gfx2_rect c, bool emit)
{
    const struct gfx2_surf *src = s->src, *dst = s->dst;
    struct gfx2_rect r = s->from, t = s->to;
    if (!aligned(src, s->fmt) || !aligned(dst, dst->fmt) || source_type(s->fmt) < 3 ||
        r128_datatype(dst->fmt) < 3 || r.w > 2048 || r.h > 2048)
        return OS32_ERR_NOSYS;
    if (alpha(dst->fmt) && !alpha(s->fmt)) return OS32_ERR_NOSYS;
    if (src == dst && r.x < c.x + c.w && c.x < r.x + r.w &&
        r.y < c.y + c.h && c.y < r.y + r.h) return OS32_ERR_NOSYS;
    u32 x = (u32)(c.x - t.x) * r.w, y = (u32)(c.y - t.y) * r.h;
    if (x % t.w || y % t.h) return OS32_ERR_NOSYS;
    x /= t.w;
    if ((s->fmt == GFX2_FMT_YUY2 || s->fmt == GFX2_FMT_UYVY) && ((r.x + x) & 1))
        return OS32_ERR_NOSYS;
    if (!emit || s->rule == GFX2_RULE_DST) return 0;
    y /= t.h;

    /* Source and destination factors, indexed by GFX2_RULE_*. */
    static const u8 factors[][2] = {
        {0,0}, {1,0}, {0,1}, {1,5}, {7,1}, {6,0}, {0,4},
        {7,0}, {0,5}, {6,5}, {7,4}, {7,5}, {1,1}
    };
    bool blend = s->rule != GFX2_RULE_SRC;
    u32 control = 0x40 | (s->filter ? 0 : 0x100) |
                  (factors[s->rule][0] << 16) | (factors[s->rule][1] << 20);
    if (blend && alpha(s->fmt)) control |= 0x40000000;
    r128_engine_use(1);
    u32 *p = r128_words;
    r128_put(&p, DST_PITCH_OFFSET, r128_pitch_offset(dst));
    r128_put(&p, DP_GUI_MASTER_CNTL, 0x38cc30f2 | (r128_datatype(dst->fmt) << 8));
    r128_put(&p, DP_CNTL, 3);
    r128_put(&p, SCALE_3D_CNTL, control);
    r128_put(&p, 0x1c9c, blend ? 0x00800200 : 0x00800000);
    if (blend) r128_put(&p, 0x1cb4, 0);
    r128_put(&p, 0x1a20, source_type(s->fmt));
    r128_put(&p, 0x199c, src->pitch / r128_cpp(s->fmt) / 8);
    u32 xinc = (r.w << 16) / t.w, yinc = (r.h << 16) / t.h;
    r128_put(&p, 0x19a0, xinc);
    r128_put(&p, 0x19a4, yinc);
    r128_put(&p, 0x19a8, s->filter ? 0 : xinc >> 1);
    r128_put(&p, 0x19ac, s->filter ? 0 : yinc >> 1);
    r128_put(&p, 0x1994, r128_xy(r.h - y, r.w - x));
    r128_put(&p, 0x1998, src->gpu_off + (r.y + y) * src->pitch +
                         (r.x + x) * r128_cpp(s->fmt));
    r128_put(&p, 0x19b0, r128_xy(c.x, c.y));
    r128_put(&p, 0x19b4, r128_xy(c.h, c.w));
    return r128_send(r128_words, p - r128_words);
}

static int basic(const struct gfx2_exec *ex, bool emit)
{
    const GFX2_Op *o = ex->op;
    if (!ex->dst || !ex->src) return OS32_ERR_NOSYS;
    u32 mask = ~0u >> (32 - 8 * r128_cpp(ex->dst->fmt));
    if ((ex->planemask & mask) != mask) return OS32_ERR_NOSYS;
    struct scale s = {
        .src = ex->src, .fmt = ex->src->fmt, .dst = ex->dst, .rule = GFX2_RULE_SRC,
        .from = {o->sx, o->sy, o->sw, o->sh}, .to = {o->dx, o->dy, o->dw, o->dh}
    };
    if (o->op == GFX2_OP_STRETCH) {
        if (o->rop != 0xcc || (o->flags & ~(GFX2_F_CLIP | GFX2_F_FILTER)))
            return OS32_ERR_NOSYS;
        s.filter = o->flags & GFX2_F_FILTER;
    } else if (o->op == GFX2_OP_ALPHA) {
        if ((o->fg.x & 255) != 255 || (o->flags & ~(GFX2_F_CLIP | GFX2_F_ALPHA_PIXEL)))
            return OS32_ERR_NOSYS;
        if (o->flags & GFX2_F_ALPHA_PIXEL) {
            if (!alpha(s.src->fmt)) return OS32_ERR_NOSYS;
            s.rule = GFX2_RULE_OVER;
        } else if (alpha(s.dst->fmt)) return OS32_ERR_NOSYS;
    } else return OS32_ERR_NOSYS;
    return scale(&s, ex->clip, emit);
}

static int extended(const struct gfx2_exec *ex, bool emit)
{
    const struct gfx2_ext *x = ex->ext;
    struct scale s;
    s.rule = GFX2_RULE_SRC;
    s.filter = false;
    if (x->rec->code == 2) {
        const GFX2_Composite *c = (const void *)x->rec;
        if (c->src_kind != GFX2_SRC_SURFACE || c->mask_kind != GFX2_MASK_NONE ||
            !c->src || c->rule > GFX2_RULE_ADD) return OS32_ERR_NOSYS;
        s.src = x->ref[c->src - 1].s;
        s.fmt = s.src->fmt;
        s.dst = x->ref[c->dst - 1].s;
        if (s.dst->fmt == GFX2_FMT_ARGB1555) return OS32_ERR_NOSYS;
        s.from = (struct gfx2_rect){c->sx, c->sy, c->w, c->hgt};
        s.to = (struct gfx2_rect){c->dx, c->dy, c->w, c->hgt};
        s.rule = c->rule;
        if (s.rule == GFX2_RULE_OVER && !alpha(s.src->fmt)) s.rule = GFX2_RULE_SRC;
        if (s.rule >= GFX2_RULE_OVER_REVERSE && s.rule <= GFX2_RULE_XOR) {
            if (!alpha(s.src->fmt)) return OS32_ERR_NOSYS;
            if (s.rule != GFX2_RULE_IN_REVERSE && s.rule != GFX2_RULE_OUT_REVERSE &&
                s.dst->fmt != GFX2_FMT_ARGB8888) return OS32_ERR_NOSYS;
        }
    } else if (x->rec->code == 7) {
        const GFX2_VideoBlit *b = (const void *)x->rec;
        if (b->correct || (b->f.fmt != GFX2_VIDEO_FMT_YUY2 && b->f.fmt != GFX2_VIDEO_FMT_UYVY))
            return OS32_ERR_NOSYS;
        if (b->op == GFX2_VIDEO_OP_BLIT) {
            if (b->filter == GFX2_VIDEO_FILTER_BILINEAR) s.filter = true;
            else if (b->filter != GFX2_VIDEO_FILTER_NEAREST) return OS32_ERR_NOSYS;
        } else if (b->op != GFX2_VIDEO_OP_CONVERT) return OS32_ERR_NOSYS;
        /* gfx2_video_planes stores a pair in one XRGB8888 cell. */
        s.fmt = b->f.fmt == GFX2_VIDEO_FMT_YUY2 ? GFX2_FMT_YUY2 : GFX2_FMT_UYVY;
        s.src = x->ref[b->f.p[0].sid - 1].s;
        s.dst = x->ref[b->dst.sid - 1].s;
        s.from = (struct gfx2_rect){b->src.x, b->src.y, b->src.w, b->src.h};
        s.to = (struct gfx2_rect){b->target.x, b->target.y, b->target.w, b->target.h};
    } else return OS32_ERR_NOSYS;
    return scale(&s, ex->clip, emit);
}

int r128_scale_check(const struct gfx2_exec *ex) { return basic(ex, false); }
int r128_scale_emit(const struct gfx2_exec *ex) { return basic(ex, true); }
int r128_scale_ext_check(const struct gfx2_exec *ex) { return extended(ex, false); }
int r128_scale_ext_emit(const struct gfx2_exec *ex) { return extended(ex, true); }

void r128_engine_use(u32 what)
{
    if (r128_role == what) return;
    u32 *p = r128_words;
    if (r128_role == 2) r128_put(&p, 0x1748, 3);
    if (r128_role) r128_put(&p, SCALE_3D_CNTL, 0);
    if (r128_role == 2) {
        r128_put(&p, DP_WRITE_MASK, ~0u);
        r128_put(&p, 0x1d44, ~0u);   /* 3D の色の mask */
    }
    if (what == 2) r128_put(&p, 0x1748, 3);
    if (p != r128_words && r128_send(r128_words, p - r128_words)) return;
    r128_role = what;
}

void r128_scale_caps(GFX2_Caps *out)
{
    out->caps2d_hw |= GFX2_CAP2D(GFX2_OP_STRETCH) | GFX2_CAP2D(GFX2_OP_ALPHA);
    out->fmt_surface |= (1u << GFX2_FMT_YUY2) | (1u << GFX2_FMT_UYVY);
    for (u32 fmt = GFX2_FMT_RGB565; fmt <= GFX2_FMT_UYVY; fmt++)
        if (source_type(fmt)) out->fmt_src_stretch |= 1u << fmt;
    out->stretch_min_q16 = 1;
    out->stretch_max_q16 = 0x1000000;
}
