/* NP21/W hal-emu の HAL v2 hook。 */
#include "hal_emu.h"
#include "paging.h"
#include "io.h"
#include "sys.h"
#include "kstring.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"
#include "sys/hal/gfx/v2/gfx2_v1_display.h"

static struct {
    u32 pa, pitch, w, h, fmt;
} front;
static u32 done;

u32 he_surf_pa(const struct gfx2_surf *s)
{
    return s->pool == GFX2_POOL_VRAM ? he_vram + s->gpu_off : V2P(s->kva);
}

static int caps(void *ctx, GFX2_Caps *out)
{
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; ++i) {
        struct gfx2_adapter *a = gfx2_adapter_get(i);
        if (!a || a->v1 != ctx) continue;
        int rc = gfx2_caps_from_v1(a, out);
        if (rc) return rc;
        out->max_w = out->max_h = 4096;
        out->max_pitch = 16384;
        out->pitch_align = HE_ALIGN;
        out->vram_bytes = out->vram_cpu_bytes = he_heap_bytes;
        out->fmt_scanout = (1u << GFX2_FMT_INDEX8) | (1u << GFX2_FMT_RGB565) |
                           (1u << GFX2_FMT_XRGB8888);
        /* 32 bit の集合には通常の形式だけが入る。 */
        out->fmt_surface |= (1u << GFX2_FMT_ARGB1555) | (1u << GFX2_FMT_L8);
        out->flip_vblank = 1;
        out->tier3d_hw = out->tier3d_now = 1;
        out->max_tex_w = out->max_tex_h = 4096;
        out->max_tex_stages = out->max_rt = out->max_streams = out->max_samples = 1;
        out->max_prim = out->max_index = 65535;
        out->max_inline_words = 16000;
        out->y_bias_256 = out->vs_version = out->ps_version = 0;
        he_3d_caps(out);
        out->caps2d_hw = GFX2_CAP2D(GFX2_OP_FILL) | GFX2_CAP2D(GFX2_OP_COPY) |
                         GFX2_CAP2D(GFX2_OP_HOSTDATA) | GFX2_CAP2D(GFX2_OP_READBACK) |
                         he_2d_caps();
        return 0;
    }
    return OS32_ERR_STALE;
}

static int heap_range(void *ctx, u32 *base, u32 *size, u32 *phys)
{
    *base = 0;
    *size = he_heap_bytes;
    *phys = he_vram;
    return 0;
}

static bool depth(u32 fmt)
{
    return fmt == GFX2_FMT_Z16 || fmt == GFX2_FMT_Z24S8;
}

static int alloc(void *ctx, struct gfx2_surf *s)
{
    if (!depth(s->fmt)) return 0;
    for (u32 id = 1; id <= HE_DEPTH_MAX; ++id) {
        if (!he_send((struct he_cmd){.op = HE_DEPTH_CREATE, .arg = id, .fmt = s->fmt,
                                     .w = s->w, .h = s->h})) {
            s->priv[0] = id;
            return 0;
        }
    }
    return OS32_ERR_NOSPC;
}

static int release(void *ctx, struct gfx2_surf *s)
{
    if (depth(s->fmt))
        (void)he_send((struct he_cmd){.op = HE_DEPTH_FREE, .arg = s->priv[0]});
    return 0;
}

static int kva(void *ctx, const struct gfx2_surf *s, u8 **va)
{
    if (depth(s->fmt)) return OS32_ERR_NOSYS;
    *va = P2V(he_surf_pa(s));
    return 0;
}

static int layout(void *ctx, const struct gfx2_surf *s, struct gfx2_surf_layout *l)
{
    if (s->shape == GFX2_SHAPE_BUFFER) {
        *l = (struct gfx2_surf_layout){.levels = 1, .align = HE_ALIGN,
            .bytes = (s->bytes + HE_ALIGN - 1) & ~(HE_ALIGN - 1)};
        return 0;
    }
    if (s->shape != GFX2_SHAPE_2D || s->samples != 1 || s->tiling ||
        s->w > 4096 || s->h > 4096) return OS32_ERR_NOSYS;
    bool z = depth(s->fmt);
    if (z && (s->levels != 1 || (s->usage & GFX2_USE_TEXTURE))) return OS32_ERR_NOSYS;
    if (!z && s->fmt != GFX2_FMT_RGB565 && s->fmt != GFX2_FMT_ARGB1555 &&
        s->fmt != GFX2_FMT_ARGB4444 && s->fmt != GFX2_FMT_XRGB8888 &&
        s->fmt != GFX2_FMT_ARGB8888 && s->fmt != GFX2_FMT_L8 &&
        !(s->fmt == GFX2_FMT_INDEX8 && !(s->usage & GFX2_USE_TEXTURE)))
        return OS32_ERR_NOSYS;
    u32 cpp = gfx2_fmt_bytes(s->fmt);
    *l = (struct gfx2_surf_layout){.levels = s->levels, .align = HE_ALIGN};
    u32 w = s->w, h = s->h;
    for (u32 i = 0; i < s->levels; ++i) {
        u32 pitch = (w * cpp + HE_ALIGN - 1) & ~(HE_ALIGN - 1);
        u32 bytes = z ? PAGE_SIZE : pitch * h;
        l->level[i] = (GFX2_SurfaceLevel){l->bytes, pitch, bytes};
        l->bytes += bytes;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
    }
    l->face_bytes = l->bytes;
    return 0;
}

static int fence_emit(void *ctx, u32 v2, u32 dl)
{
    done = v2;
    return 0;
}

static int fence_state(void *ctx, u32 *completed, u32 *failed)
{
    *completed = done;
    *failed = 0;
    return 0;
}

static int fence_wait(void *ctx, u32 v2, u32 dl) { return 0; }
static int stop(void *ctx) { return 0; }

static int enum_head(void *ctx, u32 head, GFX2_HeadInfo *out)
{
    int rc = gfx2_display_enum_head(ctx, head, out);
    if (rc) return rc;
    out->max_w = 1920;
    out->max_h = 1200;
    return 0;
}

int he_set_front(u32 pa, u32 pitch, u32 w, u32 h, u32 fmt)
{
    int rc = he_send((struct he_cmd){.op = HE_MODE, .dst = pa, .dp = pitch,
                                     .w = w, .h = h, .fmt = fmt});
    if (rc) return rc;
    front.pa = pa;
    front.pitch = pitch;
    front.w = w;
    front.h = h;
    front.fmt = fmt;
    return 0;
}

static int mode_set(void *ctx, u32 head, u32 cm, const GFX2_ModeInfo *m,
                    const struct gfx2_surf *s)
{
    if (!s || !m || cm != 1) return OS32_ERR_NOSYS;
    if (head || m->w != s->w || m->h != s->h || m->fmt != s->fmt) return OS32_ERR_INVAL;
    return he_set_front(he_surf_pa(s), s->pitch, s->w, s->h, s->fmt);
}

static int flip(void *ctx, u32 head, const struct gfx2_surf *s, u32 flags, u32 dl)
{
    if (head || s->w != front.w || s->h != front.h || s->pitch != front.pitch ||
        s->fmt != front.fmt) return OS32_ERR_INVAL;
    u32 pa = he_surf_pa(s);
    int rc = he_send((struct he_cmd){.op = HE_FLIP, .dst = pa, .dp = s->pitch,
        .w = s->w, .h = s->h, .fmt = s->fmt, .flags = !!(flags & GFX2_FLIP_VBLANK)});
    if (!rc) front.pa = pa;
    return rc;
}

static int flip_done(void *ctx, u32 head, u32 *retired)
{
    *retired = !(inpd(HE_PENDING) & 1);
    return 0;
}

static int vblank_wait(void *ctx, u32 head, u32 after, u32 dl, u32 *seen)
{
    if (head) return OS32_ERR_INVAL;
    if (dl > 50000) dl = 50000;
    u32 start, now, hi;
    if (sys_time_now(&start, &hi)) return OS32_ERR_IO;
    while ((*seen = inpd(HE_VBLANK)) == after) {
        if (sys_time_now(&now, &hi)) return OS32_ERR_IO;
        if (now - start >= dl) return OS32_ERR_TIMEOUT;
    }
    return 0;
}

static int gamma(void *ctx, u32 head, const u16 *rgb)
{
    u32 pa = he_work_pa();
    kmemcpy(P2V(pa), rgb, 3 * 256 * sizeof(*rgb));
    return he_send((struct he_cmd){.op = HE_GAMMA, .src = pa, .fmt = front.fmt});
}

static int dpms(void *ctx, u32 head, u32 state)
{
    return he_send((struct he_cmd){.op = HE_DPMS, .arg = state, .fmt = front.fmt});
}

int he_present(const struct gfx2_surf *s, const struct gfx2_rect *r)
{
    u32 x = r->x * gfx2_fmt_bytes(front.fmt);
    return he_send((struct he_cmd){.op = HE_COPY, .fmt = front.fmt,
        .dst = front.pa + r->y * front.pitch + x, .dp = front.pitch,
        .src = he_surf_pa(s) + r->y * s->pitch + x, .sp = s->pitch, .w = r->w, .h = r->h});
}

int he_front_row(int x, int y, u32 n, const void *in)
{
    u32 cpp = gfx2_fmt_bytes(front.fmt);
    kmemcpy(P2V(front.pa + y * front.pitch + x * cpp), in, n * cpp);
    return 0;
}

static bool usable(const struct gfx2_surf *s)
{
    return s && s->w <= 4096 && s->h <= 4096 && s->pitch <= 16384 &&
           (s->pool == GFX2_POOL_VRAM || s->pool == GFX2_POOL_SYSMEM) &&
           s->fmt >= GFX2_FMT_INDEX8 && s->fmt <= GFX2_FMT_ARGB8888;
}

u32 he_palette_pa(const u32 *pal)
{
    u32 pa = he_work_pa();
    kmemcpy(P2V(pa), pal, 256 * sizeof(*pal));
    return pa;
}

static bool basic_2d(const struct gfx2_exec *ex)
{
    const GFX2_Op *o = ex->op;
    switch (o->op) {
    case GFX2_OP_FILL:
        if (!ex->pat && !(o->flags & (GFX2_F_PAT | GFX2_F_DSTKEY))) return true;
        break;
    case GFX2_OP_COPY:
        if (usable(ex->src) && ex->src->fmt == GFX2_FMT_RGB565 &&
            ex->dst->fmt == GFX2_FMT_INDEX8 && o->rop == GFX2_ROP_SRCCOPY &&
            !ex->pat && !(o->flags & ~GFX2_F_CLIP)) return true;
        if (usable(ex->src) && ex->src->fmt == ex->dst->fmt && !ex->pat &&
            !(o->flags & ~(GFX2_F_CLIP | GFX2_F_SRCKEY)) &&
            (!(o->flags & GFX2_F_SRCKEY) || o->skey.v == o->skey.x) &&
            (o->rop >> 4) == (o->rop & 15) &&
            (o->src != o->dst || ex->src->pitch == ex->dst->pitch)) return true;
        break;
    case GFX2_OP_HOSTDATA:
        if (!(o->flags & ~GFX2_F_CLIP)) return true;
        break;
    }
    return false;
}

static int check(void *ctx, const struct gfx2_exec *ex)
{
    if (ex->ext) {
        if (ex->ext->rec->code == GFX2_EXT_VIDEO_BLIT) return he_video_check(ex);
        if (ex->ext->rec->code != GFX2_EXT_LIST) return OS32_ERR_NOSYS;
        int rc = he_mpeg_check(ex);
        return rc == OS32_ERR_NOSYS ? he_3d_check(ex) : rc;
    }
    const GFX2_Op *o = ex->op;
    if (o->op == GFX2_OP_READBACK) return usable(ex->src) ? 0 : OS32_ERR_NOSYS;
    if (!usable(ex->dst)) return OS32_ERR_NOSYS;
    struct gfx2_exec shape;
    if (!ex->planemask) {   /* gfx2_check_op は形だけを渡す。矩形の全体で答える */
        shape = *ex;
        shape.planemask = ~0u;
        shape.clip = (struct gfx2_rect){o->dx, o->dy, o->dw, o->dh};
        ex = &shape;
    }
    u32 mask = ~0u >> (32 - gfx2_fmt_bytes(ex->dst->fmt) * 8);
    if ((ex->planemask & mask) != mask) return OS32_ERR_NOSYS;
    if (basic_2d(ex)) return 0;
    if (ex->src && !usable(ex->src)) return OS32_ERR_NOSYS;
    return he_2d_check(ex);
}

static int emit(void *ctx, const struct gfx2_exec *ex, u32 fence)
{
    if (ex->ext) {
        if (ex->ext->rec->code == GFX2_EXT_VIDEO_BLIT) return he_video_emit(ex);
        if (ex->ext->rec->code != GFX2_EXT_LIST) return OS32_ERR_NOSYS;
        return he_mpeg_check(ex) == 0 ? he_mpeg_emit(ex) : he_3d_emit(ex);
    }
    const GFX2_Op *o = ex->op;
    const struct gfx2_rect *r = &ex->clip;
    if (r->w <= 0 || r->h <= 0) return 0;
    if (!basic_2d(ex)) return he_2d_emit(ex);
    const struct gfx2_surf *d = ex->dst;
    u32 cpp = gfx2_fmt_bytes(d->fmt);
    u32 dst = he_surf_pa(d) + r->y * d->pitch + r->x * cpp;
    int x = r->x - o->dx, y = r->y - o->dy;
    if (o->op == GFX2_OP_HOSTDATA) {
        const u8 *p = ex->cpu + y * ex->cpu_pitch + x * cpp;
        for (int j = 0; j < r->h; ++j)
            kmemcpy(P2V(dst + j * d->pitch), p + j * ex->cpu_pitch, r->w * cpp);
        return 0;
    }
    struct he_cmd c = {.fmt = d->fmt, .dst = dst, .dp = d->pitch,
                       .w = r->w, .h = r->h, .arg = o->rop};
    if (o->op == GFX2_OP_FILL) {
        c.op = HE_FILL;
        c.fg = o->fg.v;
        if (o->rop != GFX2_ROP_PATCOPY) c.flags = HE_ROP;
    } else if (o->op == GFX2_OP_COPY) {
        if (ex->src->fmt != d->fmt) {
            return he_send((struct he_cmd){.op = HE_COPY_INDEX8, .fmt = GFX2_FMT_RGB565,
                .dst = dst, .dp = d->pitch, .w = r->w, .h = r->h,
                .src = he_surf_pa(ex->src) + (o->sy + y) * ex->src->pitch + (o->sx + x) * 2,
                .sp = ex->src->pitch, .flags = HE_PALETTE, .aux = he_palette_pa(ex->pal)});
        }
        c.op = HE_COPY;
        c.sp = ex->src->pitch;
        c.src = he_surf_pa(ex->src) + (o->sy + y) * c.sp + (o->sx + x) * cpp;
        if (o->flags & GFX2_F_SRCKEY) {
            c.flags = HE_KEY;
            c.fg = o->skey.v;
        }
        if (o->rop != GFX2_ROP_SRCCOPY) c.flags |= HE_ROP;
    } else return OS32_ERR_NOSYS;
    return he_send(c);
}

static int readback(void *ctx, const struct gfx2_exec *ex, u8 *buf)
{
    const GFX2_Op *o = ex->op;
    const struct gfx2_surf *s = ex->src;
    u32 cpp = gfx2_fmt_bytes(s->fmt);
    u32 src = he_surf_pa(s) + o->sy * s->pitch + o->sx * cpp;
    for (u32 i = 0; i < o->sh; ++i)
        kmemcpy(buf + i * o->pitch, P2V(src + i * s->pitch), o->sw * cpp);
    return 0;
}

const GfxBackendV2 hal_emu_v2 = {
    .abi = GFX_HAL2_ABI, .ctx = &gfx_backend_hal_emu,
    .caps = caps,
    .check = check,
    .heap_range = heap_range,
    .alloc = alloc,
    .layout = layout,
    .release = release,
    .kva = kva,
    .gart_bind = gfx2_display_gart_bind,
    .gart_unbind = gfx2_display_gart_unbind,
    .emit = emit,
    .readback = readback,
    .kick = gfx2_display_kick,
    .fence_emit = fence_emit,
    .fence_state = fence_state,
    .fence_wait = fence_wait,
    .enum_head = enum_head,
    .enum_conn = gfx2_display_enum_conn,
    .enum_mode = gfx2_display_enum_mode,
    .edid = gfx2_display_edid,
    .mode_set = mode_set,
    .flip = flip,
    .flip_done = flip_done,
    .vblank_wait = vblank_wait,
    .palette = he_palette,
    .gamma = gamma,
    .cursor_image = gfx2_display_cursor_image,
    .cursor_move = gfx2_display_cursor_move,
    .cursor_show = gfx2_display_cursor_show,
    .dpms = dpms,
    .stop = stop,
    .decode = he_video_decode,
};
