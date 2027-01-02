/* GFX3D_GEFORCE §4.9. The single-record paths share the DRAW checks. */
#include "gf_draw_transfer.h"
#include "gf3d.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"
#include "os32_gfx2_ext2d.h"
#include "os32_gfx2_video.h"

enum { DIAGONAL_LINES = 1 };

struct quad {
    struct gfx2_ext_ref ref[2];
    struct gfx2_ext local;
    const struct gfx2_ext *x;
    struct gfx2_3d_state st;
    GFX2_3dTarget target;
    GFX2_3dRaster raster;
    GFX2_3dBlend blend;
    GFX2_3dTexture tex[2];
    GFX2_3dDraw draw;
    struct { GFX2_3dVertex v; GFX2_3dAttr extra[4]; u32 data[40]; } vertex;
    GXRect dst, src, mask;
    u32 color, filter, words;
    const GFX2_PalBlit *pal;
    const GFX2_VideoFrame *video;
    const int *matrix;
    const u32 *fp;
};

/* XN nv40_exa.c, NVAccelInitNV40TCL. TEX variants per §4.9. */
static const u32 masks[][12] = {
  {
    0x1702b102, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x17009e00, 0x1ff5c801, 0x0001c800, 0x3fe1c800,
    0x02001e81, 0x1c9dc800, 0x0001fe04, 0x0001c800,
  },
  {
    0x17009f00, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x1702be02, 0x1c95c801, 0x0001c800, 0x3fe1c800,
    0x02001e81, 0x1c9dc800, 0x0001c804, 0x0001c800,
  },
  {
    0x17009102, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x1702be00, 0x1ff5c801, 0x0001c800, 0x3fe1c800,
    0x02001e81, 0x1c9dfe04, 0x0001c800, 0x0001c800,
  },
  {
    0x1702b102, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x01403e80, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x02001e81, 0x1c9dc800, 0x0001fe04, 0x0001c800,
  },
  {
    0x01403e80, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x1702be02, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x02001e81, 0x1c9dc800, 0x0001c804, 0x0001c800,
  },
  {
    0x01403e80, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x1702be02, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x02001e81, 0x1c9dfe00, 0x0001c804, 0x0001c800,
  },
};
static const u32 nv12[] = {
    0x17028200, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x04000e02, 0x1c9c0000, 0x00000002, 0x0001f202,
    0x3f9507c8, 0xbf5ee393, 0x3f078fef, 0xbf8a6762,
    0x1704ac80, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x04000e02, 0x1c9cab00, 0x0001c802, 0x0001c804,
    0x00000000, 0xbec890d6, 0x40011687, 0x00000000,
    0x04000e81, 0x1c9d5500, 0x0001c802, 0x0001c804,
    0x3fcc432d, 0xbf501a37, 0x00000000, 0x00000000,
};
static int matrix_fragment(struct gf_v2 *g, const int *matrix, u32 dl)
{
    static const int base[3][4] = {
        {298, 0, 409, -57120}, {298, -100, -208, 34656}, {298, 516, 0, -70816}
    };
    u32 fp[40] = {
        [4] = 0x02000e02, 0x1c9c0000, 0x0001c802, 0x0001c800,
        [16] = 0x04000e02, 0x1c9cab00, 0x0001c802, 0x0001c804,
        [24] = 0x04000e02, 0x1c9d5500, 0x0001c802, 0x0001c804,
        [32] = 0x03000e81, 0x1c9dc804, 0x0001c802, 0x0001c800
    };
    for (u32 i = 0; i < 4; ++i) {
        fp[i] = nv12[i];
        fp[12+i] = nv12[12+i];
    }
    for (u32 i = 0; i < 3; ++i) {
        const int *m = matrix + 4*i;
        for (u32 c = 0; c < 4; ++c) {
            int n = m[0]*base[0][c] + m[1]*base[1][c] + m[2]*base[2][c];
            if (c == 3) n += 256*m[3];
            fp[(c ? 12 + 8*c : 8) + i] = gf3d_f32(n, c == 3 ? 16711680 : 65536);
        }
    }
    /* The caller's matrix is transient. Only reuse the same generated words. */
    static u32 last[40];
    for (u32 i = 0; i < 40; ++i) {
        if (last[i] != fp[i] && gf3d.quad_words == last) gf3d.quad_words = NULL;
        last[i] = fp[i];
    }
    return gf3d_fragment_put(g, last, 40, 0x04000000, dl);
}

static const u32 bicubic[] = {
    0x01008600, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x03000800, 0x1c9caa00, 0x00000002, 0x0001c800,
    0x3f000000, 0x00000000, 0x00000000, 0x00000000,
    0x03000202, 0x1c9dc800, 0x00000002, 0x0001c800,
    0x3f000000, 0x00000000, 0x00000000, 0x00000000,
    0x17000f82, 0x1c9d5400, 0x0001c800, 0x0001c800,
    0x02001404, 0x1c9ca104, 0x0000a002, 0x0001c800,
    0xbf800000, 0x3f800000, 0x00000000, 0x00000000,
    0x17000e86, 0x1c9dc804, 0x0001c800, 0x0001c800,
    0x02000a04, 0x1c9ca10c, 0x0000a002, 0x0001c800,
    0xbf800000, 0x3f800000, 0x00000000, 0x00000000,
    0x03001e04, 0x1c9c8800, 0x0001c808, 0x0001c800,
    0x17020402, 0x1c9d5c08, 0x0001c800, 0x0001c800,
    0x04400282, 0x1c9f5504, 0x0000aa04, 0x0000aa04,
    0x17020400, 0x1c9d9808, 0x0001c800, 0x0001c800,
    0x04401080, 0x1c9f5504, 0x0000aa00, 0x0000aa00,
    0x17020200, 0x1c9c8c08, 0x0001c800, 0x0001c800,
    0x04400282, 0x1c9d5504, 0x0001c800, 0x0001c904,
    0x17020200, 0x1555c808, 0x0001c800, 0x0001c800,
    0x04400280, 0x1c9d5504, 0x0001c800, 0x0001ff00,
    0x04401080, 0x1c9f550c, 0x00000104, 0x00000104,
    0x1704ac80, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x04400280, 0x1c9d550c, 0x0001c900, 0x0001ff00,
    0x04400e82, 0x1c9c0100, 0x00000002, 0x0001f202,
    0x3f9507c8, 0xbf5ee393, 0x3f078fef, 0xbf8a6762,
    0x04400e82, 0x1c9cab00, 0x0001c802, 0x0001c904,
    0x00000000, 0xbec890d6, 0x40011687, 0x00000000,
    0x04400e81, 0x1c9d5500, 0x0001c802, 0x0001c904,
    0x3fcc432d, 0xbf501a37, 0x00000000, 0x00000000,
};

static u32 rgb(u32 fmt, u32 v)
{
    if (fmt != GFX2_FMT_RGB565) return v & 0xffffff;
    u32 r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    return (r << 19) | (r << 14 & 0x70000) | (g << 10) | (g << 4 & 0x300) |
           (b << 3) | (b >> 2);
}

static void texture(struct quad *q, u32 unit, u32 sid, bool keyed, u32 key)
{
    if (!sid) return;
    q->tex[unit] = (GFX2_3dTexture){.unit = unit, .sid = sid, .env = 1,
        .wrap_s = 2, .wrap_t = 2, .wrap_r = 2, .key = key,
        .flags = GFX2_TX_UNNORMALIZED | (keyed ? GFX2_TX_KEY : 0)};
    q->st.tex[unit] = &q->tex[unit];
}

static void mix(struct quad *q, u32 src, u32 dst)
{
    if (src == 1 && !dst) return;
    q->blend = (GFX2_3dBlend){.flags = 2, .src_rgb = src, .src_a = src,
                             .dst_rgb = dst, .dst_a = dst};
}

static int composite(struct quad *q, const GFX2_Composite *c)
{
    static const u8 factors[][2] = {
        {0,0}, {1,0}, {0,1}, {1,5}, {7,1}, {6,0}, {0,4},
        {7,0}, {0,5}, {6,5}, {7,4}, {7,5}, {1,1}
    };
    u32 src = factors[c->rule][0], dst = factors[c->rule][1];
    bool component = c->mask_kind == GFX2_MASK_COMPONENT;
    if (component && (dst == 4 || dst == 5)) {
        if (src) return OS32_ERR_NOSYS;
        dst -= 2;
    }
    if (gfx2_ext_surf(q->x, c->dst)->fmt != GFX2_FMT_ARGB8888 && src >= 6)
        src = src == 6;
    mix(q, src, dst);
    q->dst = (GXRect){c->dx, c->dy, c->w, c->hgt};
    q->src = (GXRect){c->sx, c->sy, c->w, c->hgt};
    q->mask = (GXRect){c->mx, c->my, c->w, c->hgt};
    texture(q, 0, c->src, false, 0);
    texture(q, 1, c->mask, false, 0);
    if (!c->src) q->color = c->solid;
    if (c->mask) q->fp = masks[(c->src ? 0 : 3) + (component ? (dst == 2 || dst == 3 ? 2 : 1) : 0)];
    return 0;
}

static int draw_op(struct quad *q, const struct gfx2_exec *ex)
{
    const GFX2_Op *op = ex->op;
    u32 fmt = ex->dst->fmt, alpha = op->fg.x & 255;
    if (op->flags & GFX2_F_DSTKEY) return OS32_ERR_NOSYS;
    if (op->op != GFX2_OP_ALPHA &&
        ((op->flags & GFX2_F_PAT) || (~ex->planemask & gf_v2_fullmask(fmt))))
        return OS32_ERR_NOSYS;
    if (op->op == GFX2_OP_LINE) {
        int logic = gf_v2_fill_alu(op->rop);
        if (!DIAGONAL_LINES || logic < 0) return OS32_ERR_NOSYS;
        if (logic != 3) q->blend = (GFX2_3dBlend){.flags = 4, .logic = logic};
        q->color = fmt == GFX2_FMT_ARGB8888 ? op->fg.v : 0xff000000 | rgb(fmt, op->fg.v);
        q->draw.prim = 2;
        q->draw.count = 2;
        return 0;
    }
    if (!ex->src) return OS32_ERR_NOSYS;
    q->dst = (GXRect){op->dx, op->dy, op->dw, op->dh};
    q->src = (GXRect){op->sx, op->sy, op->sw, op->sh};
    if (op->op == GFX2_OP_COPY) {
        if (ex->src->fmt == GFX2_FMT_ARGB8888 || op->rop != 0xcc ||
            op->skey.v != op->skey.x) return OS32_ERR_NOSYS;
        texture(q, 0, 2, true, rgb(ex->src->fmt, op->skey.v));
    } else {
        texture(q, 0, 2, false, 0);
        if (op->flags & GFX2_F_ALPHA_PIXEL) {
            q->tex[0].env = 0;
            q->color = alpha * 0x01010101;
            mix(q, 1, 5);
        } else {
            if (fmt == GFX2_FMT_ARGB8888 && ex->src->fmt == fmt) return OS32_ERR_NOSYS;
            if (alpha != 255) {
                mix(q, 13, 14);
                q->blend.color = alpha << 24;
            }
        }
    }
    return 0;
}

static int setup(struct quad *q, const struct gfx2_exec *ex, bool backing)
{
    q->color = ~0u;
    q->draw = (GFX2_3dDraw){.prim = 6, .count = 4};
    q->target.ncolor = 1;
    q->target.color[0].sid = 1;
    q->x = ex->ext;
    if (!q->x) {
        if (!ex->dst) return OS32_ERR_NOSYS;
        q->ref[0] = (struct gfx2_ext_ref){ex->dst, GFX2_CPU_W};
        q->ref[1] = (struct gfx2_ext_ref){ex->src, GFX2_CPU_R};
        q->local = (struct gfx2_ext){NULL, 0, q->ref, 2};
        q->x = &q->local;
        return draw_op(q, ex);
    }
    const void *rec = q->x->rec;
    if (q->x->rec->code == GFX2_EXT_COMPOSITE) return composite(q, rec);
    if (q->x->rec->code == GFX2_EXT_PAL_BLIT) {
        q->pal = rec;
        const GFX2_Op *op = &q->pal->op;
        const struct gfx2_surf *s = gfx2_ext_surf(q->x, op->src);
        if (s->pool == GFX2_POOL_SYSMEM || (s->flags & GFX2_SF_ALIAS) ||
            s == gfx2_ext_surf(q->x, op->dst) || s->w > 4096 || s->h > 4096 ||
            op->dw % op->sw || op->dh % op->sh ||
            op->dw > 10 * op->sw || op->dh > 10 * op->sh) return OS32_ERR_NOSYS;
        q->dst = (GXRect){op->dx, op->dy, op->dw, op->dh};
        q->src = (GXRect){op->sx, op->sy, op->sw, op->sh};
        return 0;
    }
    if (q->x->rec->code == GFX2_EXT_VIDEO_BLIT) {
        const GFX2_VideoBlit *v = rec;
        q->video = &v->f;
        q->dst = v->target;
        q->src = v->src;
        q->filter = v->op == GFX2_VIDEO_OP_CONVERT ? GFX2_VIDEO_FILTER_NEAREST : v->filter;
        if (v->correct) {
            if (q->filter == GFX2_VIDEO_FILTER_BICUBIC) return OS32_ERR_NOSYS;
            q->matrix = v->matrix;
        }
        q->target.color[0].sid = v->dst.sid;
    } else {
        const GFX2_VideoOverlaySet *v = rec;
        q->target.color[0].sid = 4;
        q->dst = v->target;
        if (backing) {
            const struct gfx2_surf *back = gfx2_ext_surf(q->x, 5);
            texture(q, 0, 5, true, rgb(back->fmt, v->key));
            q->src = v->target;
            return 0;
        }
        q->video = &v->f;
        q->src = v->src;
        q->filter = v->filter;
    }
    if (q->video->fmt != GFX2_VIDEO_FMT_NV12) return OS32_ERR_NOSYS;
    for (u32 i = 0; i < 2; ++i) {
        const struct gfx2_surf *s = q->x->ref[i].s;
        if (s->pool == GFX2_POOL_SYSMEM || (s->flags & GFX2_SF_ALIAS) ||
            s == gfx2_ext_surf(q->x, q->target.color[0].sid)) return OS32_ERR_NOSYS;
    }
    if (q->filter == GFX2_VIDEO_FILTER_BICUBIC &&
        (q->dst.w < 2 * q->src.w || q->dst.h < 2 * q->src.h)) return OS32_ERR_NOSYS;
    return 0;
}

u32 *gf3d_quad_attrs(GFX2_3dVertex *v, u32 stride, u32 count)
{
    v->n = stride == 40 ? 5 : 4;
    v->inline_words = count * stride / 4;
    GFX2_3dAttr *a = v->a;
    a[0] = (GFX2_3dAttr){0, 0, 0, stride, GFX2_ATTR_F32, 4};
    a[1] = (GFX2_3dAttr){3, 0, 16, stride, GFX2_ATTR_BGRA8, 4};
    a[2] = (GFX2_3dAttr){4, 0, 20, stride, GFX2_ATTR_BGRA8, 4};
    a[3] = (GFX2_3dAttr){8, 0, 24, stride, GFX2_ATTR_F32, 2};
    if (v->n == 5) a[4] = (GFX2_3dAttr){9, 0, 32, stride, GFX2_ATTR_F32, 2};
    return (u32 *)(a + v->n);
}

static void vertices(struct quad *q, const GFX2_Op *op)
{
    GFX2_3dVertex *v = &q->vertex.v;
    u32 stride = q->video || q->st.tex[1] ? 40 : 32;
    u32 *p = gf3d_quad_attrs(v, stride, q->draw.count);
    for (u32 i = 0; i < q->draw.count; ++i, p += stride / 4) {
        int x = i & 1, y = i >> 1;
        if (q->draw.prim == 2) {
            p[0] = gf3d_f32(2 * (i ? op->sx : op->dx) + 1, 2);
            p[1] = gf3d_f32(2 * (i ? op->sy : op->dy) + 1, 2);
        } else {
            p[0] = gf3d_f32(q->dst.x + x * q->dst.w, 1);
            p[1] = gf3d_f32(q->dst.y + y * q->dst.h, 1);
        }
        p[2] = 0;
        p[3] = 0x3f800000;
        p[4] = q->color;
        p[5] = 0xff000000;
        int s = q->src.x + x * q->src.w, t = q->src.y + y * q->src.h;
        p[6] = gf3d_f32(s, 1);
        p[7] = gf3d_f32(t, 1);
        if (v->n == 5) {
            p[8] = q->video ? gf3d_f32(s, 2) : gf3d_f32(q->mask.x + x * q->mask.w, 1);
            p[9] = q->video ? gf3d_f32(t, 2) : gf3d_f32(q->mask.y + y * q->mask.h, 1);
        }
    }
}

static int quad_plan(struct gf_v2 *g, const struct gfx2_exec *ex, struct quad *q, bool backing)
{
    if (g->lost || !gf3d.ready || !g->ch || gf3d.epoch != g->ch->epoch)
        return OS32_ERR_NOSYS;
    int rc = setup(q, ex, backing);
    if (rc) return rc;
    const struct gfx2_ext *x = q->x;
    const struct gfx2_surf *d = gfx2_ext_surf(x, q->target.color[0].sid);
    if (d->pool != GFX2_POOL_VRAM || (d->gpu_off & 63) || d->w > 4096 || d->h > 4096 ||
        d->fmt < GFX2_FMT_RGB565 || d->fmt > GFX2_FMT_ARGB8888 ||
        ((q->video || q->pal) && d->fmt == GFX2_FMT_ARGB8888)) return OS32_ERR_NOSYS;
    struct gfx2_3d_state *st = &q->st;
    st->target = &q->target;
    st->raster = &q->raster;
    st->blend = &q->blend;
    st->vertex = &q->vertex.v;
    struct gfx2_rect r = ex->clip;
    if (ex->ext && (r.w <= 0 || r.h <= 0))
        r = (struct gfx2_rect){q->dst.x, q->dst.y, q->dst.w, q->dst.h};
    q->raster = (GFX2_3dRaster){.flags = GFX2_RS_SCISSOR, .sx = r.x, .sy = r.y,
                                .sw = r.w, .sh = r.h};
    if (ex->ext) {
        if (!gfx2_3d_rect(x, st, 0, &r)) return OS32_ERR_NOSYS;
        q->raster.sx = r.x;
        q->raster.sy = r.y;
        q->raster.sw = r.w;
        q->raster.sh = r.h;
    }
    vertices(q, ex->op);
    /* Fixed VP (2 + 6*5 + 6), texture flush, fragment binding and NOP. */
    struct gf3d_need need = {.words = GF3D_DEFAULT_WORDS + 38 + 4 + 6 + 2};
    if (q->pal) need.words += 22;
    if (q->video) need.words += q->filter == GFX2_VIDEO_FILTER_BICUBIC ? 33 : 22;
    if ((rc = gf3d_target_check(g, x, st, &need)) ||
        (rc = gf3d_state_check(g, x, st, &need)) ||
        (rc = gf3d_vertex_check(g, x, st, &need)) ||
        (rc = gf3d_draw_check(g, x, st, &q->draw, &need))) return rc;
    for (u32 i = 0; i < 2; ++i) {
        if (!st->tex[i]) continue;
        const struct gfx2_surf *s = gfx2_ext_surf(x, q->tex[i].sid);
        if (s == d || s->fmt == GFX2_FMT_INDEX8 || (s->flags & GFX2_SF_ALIAS))
            return OS32_ERR_NOSYS;
        /* Unit 1 may still read an A8 composite mask. */
        if (i == 0 && (s->fmt == GFX2_FMT_A8 || s->fmt == GFX2_FMT_L8 ||
                       s->fmt == GFX2_FMT_ARGB1555)) return OS32_ERR_NOSYS;
        rc = gf3d_texture_check(g, x, st, i, &need);
        if (rc) return rc;
    }
    q->words = need.words;
    return 0;
}

/* NVXVComputeBicubicFilter, with a common denominator of 24 * 1024^3. */
static i64 weight(i64 t)
{
    const i64 d = 1024;
    if (t < 0) t = -t;
    if (t < d) return (18*t - 33*d)*t*t + 18*d*d*d;
    return ((-6*t + 33*d)*t - 60*d*d)*t + 36*d*d*d;
}

/* The signed result fits one byte. Avoid a 64-bit division import. */
static u8 coefficient(i64 n, i64 d)
{
    i64 rem = (n < 0 ? -n : n) * 127;
    int value = 0;
    for (int i = 7; i >= 0; --i) {
        if (rem < (d << i)) continue;
        rem -= d << i;
        value |= 1 << i;
    }
    return n < 0 ? -value : value;
}

static int filter_table(struct gf_v2 *g, u32 dl)
{
    static u32 table[512];
    for (int i = 0; i < 512; ++i) {
        i64 x = 2*i + 1, w1 = weight(x), w3 = weight(x - 2048);
        i64 a = weight(x + 1024) + w1, b = weight(x - 1024) + w3;
        table[i] = coefficient(a, 24LL << 30) |
            (u32)coefficient((1024 - x)*b + 1024*w3, 1024*b) << 8 |
            (u32)coefficient((1024 + x)*a - 1024*w1, 1024*a) << 16;
    }
    if (gf3d_slot_upload(g, GF3D_FRAG_BICUBIC, table, 512, dl)) return OS32_ERR_IO;
    gf3d.bicubic = 1;
    return 0;
}

static int video_texture(struct gf_v2 *g, const struct quad *q, u32 dl)
{
    u32 w = q->video->w, h = q->video->h;
    u32 filter = q->filter >= GFX2_VIDEO_FILTER_BILINEAR ? 0x02023fd6 : 0x01013fd6;
    for (u32 i = 0; i < 2; ++i) {
        const struct gfx2_surf *s = q->x->ref[i].s;
        u32 fmt = (i ? 0x0001eb28 : 0x0001e128) | (s->pool == GFX2_POOL_VRAM ? 1 : 2);
        GF3D_EMIT(g->ch, dl, 0x1a20 + 32*i, s->gpu_off, fmt, 0x00030303,
                  0x80000000, i ? 0xaa1b : 0xaaff, filter, w << 16 | h, 0);
        GF3D_EMIT(g->ch, dl, 0x1844 + 4*i, 0x00100000 | s->pitch);
        w = (w + 1) / 2;
        h = (h + 1) / 2;
    }
    if (q->filter == GFX2_VIDEO_FILTER_BICUBIC) {
        if (!gf3d.bicubic && filter_table(g, dl)) return OS32_ERR_IO;
        GF3D_EMIT(g->ch, dl, 0x1a00, gf3d.base + GF3D_FRAG_BICUBIC * GF3D_FRAG_BYTES,
                  0x00018519, 0x00030301, 0x80000000, 0xaae4, 0xf2023fd6, 0x02000001, 0);
        GF3D_EMIT(g->ch, dl, 0x1840, 0x00100000);
    }
    return 0;
}

static const u32 pal_fragment[] = {
    0x17028200, 0x1c9dc801, 0x0001c800, 0x3fe1c800,
    0x04000200, 0x1c9c0000, 0x00000002, 0x0000aa02,
    0x3f7f0000, 0x3b000000, 0x00000000, 0x00000000,
    0x17001e00, 0x1c9c0000, 0x0001c800, 0x0001c800,
    0x01401e81, 0x1c9dc800, 0x0001c800, 0x0001c800
};

static u32 expand_channel(u32 n, u32 max)
{
    return !n ? 0 : n == max ? 255 : 255 * n / max + 1;
}

static int pal_table(struct gf_v2 *g, const struct quad *q, u32 dl)
{
    static u32 pal_now[256], table[256];
    bool changed = !gf3d.pal;
    for (u32 i = 0; i < 256; ++i) {
        u32 c = q->pal->pal[i];
        if (q->x->ref[0].s->fmt == GFX2_FMT_RGB565)
            c = expand_channel(c >> 19 & 31, 31) << 16 |
                expand_channel(c >> 10 & 63, 63) << 8 | expand_channel(c >> 3 & 31, 31);
        table[i] = 0xff000000 | c;
        if (table[i] != pal_now[i]) changed = true;
    }
    if (!changed) return 0;
    if (gf3d_slot_upload(g, GF3D_FRAG_PAL, table, 256, dl)) return OS32_ERR_IO;
    for (u32 i = 0; i < 256; ++i) pal_now[i] = table[i];
    gf3d.pal = 1;
    return 0;
}

static int issue_quad(struct gf_v2 *g, const struct quad *q, bool backing, u32 dl)
{
    const struct gfx2_3d_state *st = &q->st;
    const struct gfx2_ext *x = q->x;
    if (q->pal && pal_table(g, q, dl)) return OS32_ERR_IO;
    if (gf2_reserve(g->ch, q->words, dl) || gf3d_defaults(g, backing, dl) ||
        gf3d_target(g, x, st, dl) || gf3d_state(g, x, st, dl) ||
        gf3d_vertex_fixed(g, dl)) return OS32_ERR_IO;
    for (u32 i = 0; i < 2; ++i)
        if (st->tex[i] && gf3d_texture(g, x, st, i, dl)) return OS32_ERR_IO;
    if (q->video && video_texture(g, q, dl)) return OS32_ERR_IO;
    if (q->pal) {
        const struct gfx2_surf *s = x->ref[1].s;
        u32 fmt = 0x0001e128 | (s->pool == GFX2_POOL_VRAM ? 1 : 2);
        GF3D_EMIT(g->ch, dl, 0x1a20, s->gpu_off, fmt, 0x00030303,
                  0x80000000, 0xaaff, 0x01013fd6, s->w << 16 | s->h, 0);
        GF3D_EMIT(g->ch, dl, 0x1844, 0x00100000 | s->pitch);
        GF3D_EMIT(g->ch, dl, 0x1a00, gf3d.base + GF3D_FRAG_PAL * GF3D_FRAG_BYTES,
                  0x00018519, 0x00030303, 0x80000000, 0xaae4, 0x01013fd6, 0x01000001, 0);
        GF3D_EMIT(g->ch, dl, 0x1840, 0x00100000);
    }
    GF3D_EMIT(g->ch, dl, 0x1fd8, 2);
    GF3D_EMIT(g->ch, dl, 0x1fd8, 1);
    int rc;
    if (q->matrix) rc = matrix_fragment(g, q->matrix, dl);
    else if (q->pal) rc = gf3d_fragment_put(g, pal_fragment, 20, 0x04000000, dl);
    else if (q->video) {
        bool cubic = q->filter == GFX2_VIDEO_FILTER_BICUBIC;
        rc = gf3d_fragment_put(g, cubic ? bicubic : nv12, cubic ? 116 : 32, 0x04000000, dl);
    } else if (q->fp) rc = gf3d_fragment_put(g, q->fp, 12, 0x02000000, dl);
    else rc = gf3d_fragment_one(g, x, st, dl);
    if (rc || gf3d_vertex(g, x, st, dl) || gf3d_draw(g, x, st, &q->draw, dl))
        return OS32_ERR_IO;
    GF3D_EMIT(g->ch, dl, 0x0110, 0);
    return 0;
}

static int quads(struct gf_v2 *g, const struct gfx2_exec *ex, bool issue, u32 dl)
{
    bool keyed = ex->ext && ex->ext->rec->code == GFX2_EXT_OVERLAY_SET &&
                 ((const GFX2_VideoOverlaySet *)ex->ext->rec)->key_mode;
    for (int i = 0; i <= keyed; ++i) {
        struct quad q = {0};
        int rc = quad_plan(g, ex, &q, i != 0);
        if (rc) return rc;
        if (issue && issue_quad(g, &q, i != 0, dl)) return OS32_ERR_IO;
    }
    return 0;
}

int gf3d_quad_check(struct gf_v2 *g, const struct gfx2_exec *ex)
{
    return quads(g, ex, false, 0);
}

int gf3d_quad_emit(struct gf_v2 *g, const struct gfx2_exec *ex, u32 dl)
{
    return quads(g, ex, true, dl);
}
