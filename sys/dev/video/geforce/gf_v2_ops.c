/* HAL_V2_DESIGN sections 4, 11-6: adapt checked HAL operations to layer 3.
 * ROP state/draw separation follows MIT xf86-video-nouveau nv04_exa.c:31-85,
 * 141-160. Hardware methods remain in hwdev/gf; no MMIO here. */
#include "sys/kern/mm/pgalloc.h"
#include "sys/kern/mm/paging.h"
#include "gf_draw_transfer.h"
#include "display/api.h"
#include "geforce_module.h"
#include "feature5.h"
#include "gf3d.h"
#include "gf_prop.h"
#include "sys/hal/gfx/v2/video.h"

/* GFX_LIB2_D4 §2: physical combinations only, independent of execution. */
static u32 gf_video_query(void *ctx, u32 pci_id, u32 code)
{
    (void)ctx;
    if (pci_id != 0x022110deu) return 0;
    for (u32 f = GFX2_VIDEO_FMT_YUY2; f <= GFX2_VIDEO_FMT_UYVY; ++f) {
        if (code == GFX2_VIDEO_CAP(GFX2_VIDEO_OP_CONVERT, f, 0) ||
            code == GFX2_VIDEO_CAP(GFX2_VIDEO_OP_BLIT, f, GFX2_VIDEO_FILTER_NEAREST) ||
            code == GFX2_VIDEO_CAP(GFX2_VIDEO_OP_BLIT, f, GFX2_VIDEO_FILTER_BILINEAR))
            return 1;
    }
    return code == GFX2_VIDEO_CAP(GFX2_VIDEO_OP_CONVERT, GFX2_VIDEO_FMT_NV12, 0) ||
           code == GFX2_VIDEO_CAP(GFX2_VIDEO_OP_BLIT, GFX2_VIDEO_FMT_NV12, GFX2_VIDEO_FILTER_BILINEAR) ||
           code == GFX2_VIDEO_CAP(GFX2_VIDEO_OP_BLIT, GFX2_VIDEO_FMT_NV12, GFX2_VIDEO_FILTER_BICUBIC);
}

const struct gfx2_video_hw_ops gf_video_hw_ops = {.query = gf_video_query};

struct gf_v2 gf_v2_inst;
#define GF_V2_MAX_DIM 4096u
#define GF_V2_PITCH_ALIGN 64u
#define GF_V2_FMT_MASK 0x1eu
#define GF_V2_OP_MASK 0x7feu

int gf_v2_idle(void)
{
    struct gf_v2 *g = &gf_v2_inst;
    u32 dl;
    int rc;
    if (!g->ch) return 0;
    rc = gf_v2_deadline(g->ch, GF_V2_STOP_US, &dl);
    return rc ? rc : gf_v2_fence_idle(g, dl);
}

void gf_v2_stopped(int rc)
{
    if (rc) {
        gf_v2_inst.lost = GF_V2_STOP_UNCONFIRMED;
        return;
    }
    gf_v2_inst.lost = 1;
    if (gf_v2_inst.ch && gf_v2_inst.ch->state == GF2_OFF)
        gf_v2_gart_reset(&gf_v2_inst);
}

static int caps(void *ctx, GFX2_Caps *o)
{
    struct gf_v2 *g = ctx;
    *o = (GFX2_Caps){0};
    o->size = sizeof(*o); o->backend_kind = LEDGER_SF_GEFORCE;
    o->tier3d_hw = 3;
    o->caps2d_hw = GFX2_CAP2D(GFX2_OP_FILL) | GFX2_CAP2D(GFX2_OP_COPY) |
        GFX2_CAP2D(GFX2_OP_MONO) |
        GFX2_CAP2D(GFX2_OP_HOSTDATA) | GFX2_CAP2D(GFX2_OP_READBACK);
    o->caps2d_sw = GF_V2_OP_MASK;
    o->exact = GF_V2_OP_MASK & ~(GFX2_CAP2D(GFX2_OP_STRETCH) | GFX2_CAP2D(GFX2_OP_ALPHA));
    o->fmt_surface = o->fmt_render2d = GF_V2_FMT_MASK;
    for (u32 fmt = GFX2_FMT_INDEX8; fmt <= GFX2_FMT_UYVY; ++fmt)
        if (gf_v2_scale_registered(fmt)) o->fmt_src_stretch |= 1u << fmt;
    if (o->fmt_src_stretch) {
        o->caps2d_hw |= GFX2_CAP2D(GFX2_OP_STRETCH);
        o->fmt_surface |= o->fmt_src_stretch;
        o->stretch_min_q16 = 1;
        o->stretch_max_q16 = 0x1000000u;
    }
    o->fmt_scanout = GF_V2_FMT_MASK & ~(1u << GFX2_FMT_ARGB8888);
    o->max_w = o->max_h = GF_V2_MAX_DIM; o->max_pitch = 0xffffu;
    o->pitch_align = GF_V2_PITCH_ALIGN; o->offset_align = 256u;
    o->scanout_align = MEM_PAGE_SIZE;
    o->max_cmds = GFX2_MAX_CMDS;
    if (g->ch && g->ch->f) o->vram_bytes = g->ch->f->imem.vram_bytes;
    o->gart_bytes = GF_V2_GART_PAGES * MEM_PAGE_SIZE; o->gart_page = MEM_PAGE_SIZE;
    o->fence_hw = o->async = 1; o->heads = GF4_HEADS;
    const struct gf4_test_ops *ops = gf_v2_disp();
    u32 routes = ops && ops->ctx ? ops->ctx->nroutes : 0;
    o->connectors = routes > GF_V2_CONN_BITS ? GF_V2_CONN_BITS : routes;
    o->palette_entries = 256; o->gamma_bits = 8;
    o->cursor_w = o->cursor_h = 64; o->cursor_fmt = 1u << GFX2_FMT_ARGB8888;
    o->flip_vblank = 1;
    const struct gf5_test_ops *features = gf_v2_features();
    struct gf5_thermal sample;
    o->thermal = features && features->therm_read && !features->therm_read(features->ctx, &sample);
    gf3d_caps(g, o);
    if (o->tier3d_now)
        o->fmt_surface |= (1u << GFX2_FMT_A8) | (1u << GFX2_FMT_L8) | (1u << GFX2_FMT_ARGB1555);
    return 0;
}

/* The core heap is one interval: take the largest unreserved hole below
 * the push buffer. Existing display/test reservations remain with v1. */
static int heap_range(void *ctx, u32 *base, u32 *size, u32 *phys)
{
    struct gf_v2 *g = ctx;
    *base = *size = *phys = 0;
    if (!g->ch) return OS32_ERR_IO;
    *phys = g->ch->bar1.base;
    u32 at = 0, end = g->ch->B;
    while (at < end) {
        u32 cursor = 0, next = end, occupied = at;
        struct gf_vram_reservation r;
        int rc;
        while ((rc = gf_vram_next(g->ch, &cursor, &r)) > 0) {
            if (r.off <= at && r.bytes > at - r.off) {
                u32 last = r.off + r.bytes;
                if (last > occupied) occupied = last;
            } else if (r.off > at && r.off < next) next = r.off;
        }
        if (rc < 0) return gf_v2_rc(rc);
        if (occupied > at) { at = occupied; continue; }
        if (next - at > *size) { *base = at; *size = next - at; }
        at = next;
    }
    return 0;
}

/* No persistent map exists for the free VRAM heap. User mappings use phys
 * from heap_range; kernel SW must use staging/readback instead of a cast. */
static int kva(void *ctx, const struct gfx2_surf *s, u8 **va)
{ (void)ctx; (void)s; *va = 0; return OS32_ERR_NOSYS; }
static int reservation_rc(int rc)
{
    if (rc == OS32_ERR_INVAL || rc == OS32_ERR_NOSPC || rc == OS32_ERR_NOSYS) return rc;
    return gf_v2_rc(rc);
}
static int alloc(void *c, struct gfx2_surf *s) { return reservation_rc(gf_v2_alloc(c, s)); }
static int release(void *c, struct gfx2_surf *s) { return reservation_rc(gf_v2_release(c, s)); }
static int gart_bind(void *c, const u32 *p, u32 n, u32 *off) { return gf_v2_gart_bind(c, p, n, off); }
static int gart_unbind(void *c, u32 off, u32 n) { return gf_v2_gart_unbind(c, off, n); }

/* C14 aliases borrow v1 storage, bypassing G9. Resolve the current reservation
 * for every HW operand; never cache an identity across a v1 rebind. Ordinary
 * allocations retain their own identity, and layer 3 still validates both. */
int surface_for_gf3(struct gf_v2 *g, const struct gfx2_surf *in, struct gf3_surface *out)
{
    struct gf3_surface s = {in->gpu_off, in->bytes, in->pitch, in->w, in->h,
        (enum gf3_fmt)(in->fmt - GFX2_FMT_INDEX8), in->priv[0], in->priv[1],
        in->pool == GFX2_POOL_GART ? GF3_HANDLE_GART_DMA : 0};
    /* CPU band transfers preserve the packed bytes of texture-only formats. */
    if (in->fmt == GFX2_FMT_A8 || in->fmt == GFX2_FMT_L8) s.fmt = GF3_INDEX8;
    if (in->fmt == GFX2_FMT_ARGB1555) s.fmt = GF3_RGB565;
    if (in->fmt == GFX2_FMT_YUY2) s.fmt = GF3_YUY2;
    if (in->fmt == GFX2_FMT_UYVY) s.fmt = GF3_UYVY;
    if ((in->flags & GFX2_SF_ALIAS) && in->pool == GFX2_POOL_VRAM) {
        struct gf_vram_reservation v;
        u32 cursor = 0;
        int rc;
        while ((rc = gf_vram_next(g->ch, &cursor, &v)) > 0) {
            if (s.off >= v.off && s.off - v.off <= v.bytes &&
                s.bytes && s.bytes <= v.bytes - (s.off - v.off)) {
                s.reservation_id = v.reservation_id;
                s.generation = v.generation;
                break;
            }
        }
        if (rc <= 0) return rc ? rc : GF3_ESTATE;
    }
    *out = s;
    return 0;
}
static struct gf3_rect rect(struct gfx2_rect r)
{ return (struct gf3_rect){r.x, r.y, r.w, r.h}; }

/* The core clips the inclusive line bounds. sw_line excludes the last pixel. */
static int reduce_draw(struct gfx2_exec *e, GFX2_Op *op)
{
    *op = *e->op;
    e->op = op;
    if (op->op == GFX2_OP_ROP4) {
        if ((op->rop >> 8) != (u8)op->rop) return OS32_ERR_NOSYS;
        op->op = GFX2_OP_COPY;
        op->rop &= 0xff;
        return 0;
    }
    struct gfx2_rect *r = &e->clip;
    if (!e->dst || (op->sx != op->dx && op->sy != op->dy)) return OS32_ERR_NOSYS;
    if (r->w > 0 && r->h > 0) {
        if (op->sy == op->dy) {
            if (op->sx == r->x) { ++r->x; --r->w; }
            else if (op->sx == r->x + r->w - 1) --r->w;
        } else {
            if (op->sy == r->y) { ++r->y; --r->h; }
            else if (op->sy == r->y + r->h - 1) --r->h;
        }
    }
    op->op = GFX2_OP_FILL;
    return 0;
}

static int emit(void *, const struct gfx2_exec *, u32);

static int masked_copy(void *ctx, const struct gfx2_exec *ex, bool issue, u32 fence)
{
    const struct gfx2_surf *d = ex->dst, *s = ex->src;
    GFX2_Op op = *ex->op;
    struct gfx2_exec draw = *ex;
    struct gf_draw_copy copy;
    if (!d || !s || s == d || d->fmt != s->fmt ||
        d->pool != GFX2_POOL_VRAM || s->pool != GFX2_POOL_VRAM ||
        (op.flags & (GFX2_F_PAT | GFX2_F_SRCKEY | GFX2_F_DSTKEY | GFX2_F_FILTER)) ||
        (~ex->planemask & gf_v2_fullmask(d->fmt))) return OS32_ERR_NOSYS;
    draw.op = &op;
    op.rop = 0x66;
    op.fg.v = 0;
    op.bg.x = GFX2_CX_TRANSPARENT;
    for (int i = 0; i < 3; ++i) {
        op.op = i == 1 ? GFX2_OP_MONO : GFX2_OP_COPY;
        int rc = issue ? emit(ctx, &draw, fence) : gf_v2_plan(ctx, &draw, &copy);
        if (rc) return rc;
    }
    return 0;
}

static int check(void *ctx, const struct gfx2_exec *ex)
{
    if (ex->ext) {
        const struct gfx2_ext *x = ex->ext;
        switch (x->rec->code) {
        case GFX2_EXT_LIST: return gf3d_check(ctx, x);
        case GFX2_EXT_PROP: return gf_prop_check(ctx, (const void *)x->rec);
        case GFX2_EXT_COMPOSITE:
        case GFX2_EXT_PAL_BLIT:
        case GFX2_EXT_VIDEO_BLIT:
        case GFX2_EXT_OVERLAY_SET: return gf3d_quad_check(ctx, ex);
        default: return OS32_ERR_NOSYS;
        }
    }
    struct gf_draw_copy copy;
    if (gf3d_quad_op(ex->op)) return gf3d_quad_check(ctx, ex);
    if (ex->op->op == GFX2_OP_ROP4 && ex->op->rop == 0xaacc)
        return masked_copy(ctx, ex, false, 0);
    if (ex->op->op == GFX2_OP_LINE || ex->op->op == GFX2_OP_ROP4) {
        struct gfx2_exec draw = *ex;
        GFX2_Op op;
        int rc = reduce_draw(&draw, &op);
        return rc ? rc : gf_v2_plan(ctx, &draw, &copy);
    }
    return gf_v2_plan(ctx, ex, &copy);
}

static struct gf3_pattern pattern(const struct gfx2_exec *ex)
{
    struct gf3_pattern p = {.kind = GF3_PAT_MONO, .fg = ex->op->fg.v, .bg = ex->op->fg.v};
    if (!(ex->op->flags & GFX2_F_PAT)) return p;
    const struct gfx2_pattern *in = ex->pat;
    p.kind = in->kind; p.fg = in->fg.v; p.bg = in->bg.v;
    for (u32 i = 0; i < 8; i++)
        p.mono[i / 4] |= (u32)in->mono[i] << ((i % 4) * 8);
    for (u32 i = 0; i < 64; i++) p.color[i] = in->color[i];
    return p;
}

static int emit(void *ctx, const struct gfx2_exec *ex, u32 fence)
{
    if ((!ex->ext || ex->ext->rec->code != GFX2_EXT_LIST) && gf_v2_mpeg_wait(ctx))
        return OS32_ERR_IO;
    if (ex->ext) {
        const struct gfx2_ext *x = ex->ext;
        switch (x->rec->code) {
        case GFX2_EXT_LIST: return gf3d_emit(ctx, x);
        case GFX2_EXT_PROP: return gf_prop_set(ctx, (const void *)x->rec);
        case GFX2_EXT_COMPOSITE:
        case GFX2_EXT_PAL_BLIT:
        case GFX2_EXT_VIDEO_BLIT:
        case GFX2_EXT_OVERLAY_SET: {
            struct gf_v2 *g = ctx;
            u32 dl;
            if (gf_v2_deadline(g->ch, GF3_TIMEOUT_US, &dl)) return OS32_ERR_IO;
            return gf3d_quad_emit(g, ex, dl) ? OS32_ERR_IO : 0;
        }
        default: return OS32_ERR_IO;
        }
    }
    struct gf_v2 *g = ctx;
    struct gfx2_exec draw;
    GFX2_Op reduced;
    if (ex->op->op == GFX2_OP_ROP4 && ex->op->rop == 0xaacc)
        return masked_copy(ctx, ex, true, fence);
    if ((ex->op->op == GFX2_OP_LINE && !gf3d_quad_op(ex->op)) || ex->op->op == GFX2_OP_ROP4) {
        draw = *ex;
        int rc = reduce_draw(&draw, &reduced);
        if (rc) return rc;
        ex = &draw;
    }
    const GFX2_Op *op = ex->op;
    u32 dl;
    (void)fence;
    struct gf_draw_copy copy;
    /* The issuing quad_plan already validates and sizes the quad.
     * A keyed overlay (ext path) still needs both passes admitted up front. */
    int admitted = gf3d_quad_op(op) ? 0 : gf_v2_plan(g, ex, &copy);
    if (admitted) return admitted;
    if (ex->clip.w <= 0 || ex->clip.h <= 0) return 0;
    int rc = gf_v2_deadline(g->ch, GF3_TIMEOUT_US, &dl);
    if (rc) return gf_v2_rc(rc);
    if (gf3d_quad_op(op)) return gf3d_quad_emit(g, ex, dl) ? OS32_ERR_IO : 0;
    const struct gf3_surface *src = &copy.source, *dst = &copy.target;
    struct gf3_rect r = rect(ex->clip);
    struct gf3_rect sr = {op->sx + ex->clip.x - op->dx, op->sy + ex->clip.y - op->dy, r.w, r.h};
    if (op->op == GFX2_OP_COPY &&
        (ex->src->pool == GFX2_POOL_GART || ex->dst->pool == GFX2_POOL_GART)) {
        return gf_v2_rc(gf3_m2mf(g->g3, copy.in_dma, copy.out_dma,
            copy.src.off, copy.dst.off, copy.src.pitch, copy.dst.pitch,
            copy.src.rowbytes, copy.src.rows, dl));
    }
    if (op->op == GFX2_OP_FILL || op->op == GFX2_OP_COPY) {
        u8 alu = 3, subc = op->op == GFX2_OP_FILL ? GF3_SUBC_GDI : GF3_SUBC_BLIT;
        u32 mask = ex->planemask & gf_v2_fullmask(ex->dst->fmt);
        if (mask != gf_v2_fullmask(ex->dst->fmt)) {
            rc = op->op == GFX2_OP_FILL
                ? gf3_fill_emit(g->g3, dst, r, op->fg.v, copy.alu, mask, dl)
                : gf3_copy_emit(g->g3, src, dst, sr, r.x, r.y, copy.alu, mask, dl);
            return rc ? OS32_ERR_IO : 0;
        }
        bool custom = (op->flags & GFX2_F_PAT) || op->rop != (op->op == GFX2_OP_FILL ? 0xf0 : 0xcc);
        if (custom) {
            struct gf3_pattern p = pattern(ex);
            rc = gf3_rop3_set(g->g3, subc, op->rop, &p, dst->fmt, dl);
            if (rc) return OS32_ERR_IO; /* partial state must take LOST */
            alu = GF3_ALU_KEEP;
        }
        rc = op->op == GFX2_OP_FILL
            ? gf3_fill_emit(g->g3, dst, r, op->fg.v, alu, ~0u, dl)
            : gf3_copy_emit(g->g3, src, dst, sr, r.x, r.y, alu, ~0u, dl);
        if (custom) {
            int restore = gf3_rop3_set(g->g3, subc, 0xcc, 0, dst->fmt, dl);
            if (restore) return OS32_ERR_IO;
        }
        return gf_v2_rc(rc);
    }
    if (op->op == GFX2_OP_STRETCH)
        return gf_v2_rc(gf3_scale_emit(g->g3, src, dst,
            (struct gf3_rect){op->sx, op->sy, op->sw, op->sh},
            (struct gf3_rect){op->dx, op->dy, op->dw, op->dh}, r, !!(op->flags & GFX2_F_FILTER), dl));
    struct gf3_ram ram = {(void *)ex->cpu, ex->cpu_pitch * op->dh, ex->cpu_pitch};
    if (op->op == GFX2_OP_MONO) {
        return gf_v2_rc(gf3_mono_emit(g->g3, dst, (struct gf3_rect){op->dx, op->dy, op->dw, op->dh},
            &ram, op->fg.v, op->bg.v, !!(op->bg.x & GFX2_CX_TRANSPARENT), r, dl));
    }
    u32 cpp = dst->fmt == GF3_INDEX8 ? 1 : dst->fmt == GF3_RGB565 ? 2 : 4;
    ram.ptr = (void *)(ex->cpu + (r.y - op->dy) * ex->cpu_pitch + (r.x - op->dx) * cpp);
    ram.bytes -= (const u8 *)ram.ptr - ex->cpu;
    /* HAL commits a reference on this FIFO before any CPU access. */
    if (!copy.staging) return gf_v2_rc(gf3_ifc_emit(g->g3, dst, r, &ram, dl));
    return gf_v2_rc(gf3_upload(g->g3, dst, r, &ram, true, dl));
}

static int readback(void *ctx, const struct gfx2_exec *ex, u8 *buf)
{
    if (ex->ext) {
        const struct gfx2_ext *x = ex->ext;
        switch (x->rec->code) {
        case GFX2_EXT_LIST: return gf3d_query_read(ctx, x, buf);
        case GFX2_EXT_PROP: return gf_prop_get(ctx, (const void *)x->rec, (i32 *)buf);
        default: return OS32_ERR_NOSYS;
        }
    }
    struct gf_v2 *g = ctx;
    u32 dl;
    int rc = gf_v2_deadline(g->ch, GF3_TIMEOUT_US, &dl);
    if (rc) return gf_v2_rc(rc);
    struct gf3_surface s;
    rc = surface_for_gf3(g, ex->src, &s);
    if (rc) return gf_v2_rc(rc);
    /* VRAM -> PCI staging M2MF, as in MIT
     * xf86-video-nouveau/src/nouveau_exa.c:256-280. */
    const GFX2_Op *op = ex->op;
    struct gf3_ram ram = {buf, op->pitch * op->sh, op->pitch};
    return gf_v2_rc(gf3_download(g->g3, &s, (struct gf3_rect){op->sx, op->sy, op->sw, op->sh}, &ram, dl));
}
static int kick(void *c) { return gf_v2_rc(gf2_kick(((struct gf_v2 *)c)->ch)); }
static int fence_emit(void *c, u32 f, u32 us)
{
    u32 dl; int rc = gf_v2_deadline(((struct gf_v2 *)c)->ch, us, &dl);
    return gf_v2_rc(rc ? rc : gf_v2_fence_emit(c, f, dl));
}
static int fence_wait(void *c, u32 f, u32 us)
{
    u32 dl; int rc = gf_v2_deadline(((struct gf_v2 *)c)->ch, us, &dl);
    return gf_v2_rc(rc ? rc : gf_v2_fence_wait(c, f, dl));
}
static int fence_state(void *c, u32 *done, u32 *failed)
{ return gf_v2_rc(gf_v2_fence_state(c, done, failed)); }
const GfxBackendV2 gf_backend_v2 = {
    .vram_map_attr = PTE_PCD,
    .layout = gf3d_layout,
    .abi = GFX_HAL2_ABI, .ctx = &gf_v2_inst,
    .caps = caps, .check = check, .heap_range = heap_range,
    .alloc = alloc, .release = release, .kva = kva, .gart_bind = gart_bind, .gart_unbind = gart_unbind,
    .emit = emit, .readback = readback, .kick = kick,
    .fence_emit = fence_emit, .fence_state = fence_state, .fence_wait = fence_wait,
    .enum_head = gf_v2_enum_head, .enum_conn = gf_v2_enum_conn, .enum_mode = gf_v2_enum_mode, .edid = gf_v2_edid,
    .mode_set = gf_v2_mode_set, .flip = gf_v2_flip, .flip_done = gf_v2_flip_done, .vblank_wait = gf_v2_vblank_wait,
    .palette = gf_v2_palette, .gamma = gf_v2_gamma, .cursor_image = gf_v2_cursor_image,
    .cursor_move = gf_v2_cursor_move, .cursor_show = gf_v2_cursor_show, .dpms = gf_v2_dpms, .stop = gf_v2_stop
};
