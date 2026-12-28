#include "hal_emu.h"
#include "paging.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"
#include "os32_gfx2_video.h"

enum { HE_VIDEO_BLIT = 28, HE_FILTER = 8 };

static bool video_size(GXRect r)
{
    return r.w > 0 && r.w <= 4096 && r.h > 0 && r.h <= 4096;
}

static bool direct(const struct gfx2_surf *dst, GXRect t, struct gfx2_rect c)
{
    /* 能力の照会では clip が空で、target 全体を使う。 */
    return dst->fmt == GFX2_FMT_XRGB8888 &&
           (!c.w || !c.h || (c.x == t.x && c.y == t.y && c.w == t.w && c.h == t.h));
}

static int video_work(struct gfx2_adapter *a, GXRect t, u32 *pitch, u32 *off)
{
    *pitch = (t.w * 4 + HE_ALIGN - 1) & ~(HE_ALIGN - 1);
    return gfx2_heap_alloc(&a->heap, *pitch * t.h, 4096, off);
}

int he_video_check(const struct gfx2_exec *ex)
{
    const struct gfx2_ext *x = ex->ext;
    const GFX2_VideoBlit *b = (const void *)x->rec;
    const struct gfx2_surf *dst = x->ref[b->dst.sid - 1].s;
    u32 fmt = b->f.fmt;
    if ((fmt != GFX2_VIDEO_FMT_YUY2 && fmt != GFX2_VIDEO_FMT_UYVY && fmt != GFX2_VIDEO_FMT_NV12) ||
        b->correct || b->filter > GFX2_VIDEO_FILTER_BILINEAR ||
        !video_size(b->src) || !video_size(b->target) || ((b->src.x | b->src.w) & 1) ||
        (fmt == GFX2_VIDEO_FMT_NV12 && ((b->src.y | b->src.h) & 1)) ||
        (dst->fmt != GFX2_FMT_XRGB8888 && dst->fmt != GFX2_FMT_INDEX8))
        return OS32_ERR_NOSYS;
    for (u32 i = 0; i < x->nref; ++i) {
        const struct gfx2_surf *s = x->ref[i].s;
        if ((s->pool != GFX2_POOL_VRAM && s->pool != GFX2_POOL_SYSMEM) || s->pitch > 65535)
            return OS32_ERR_NOSYS;
    }
    if (direct(dst, b->target, ex->clip)) return 0;
    struct gfx2_adapter *a = gfx2_adapter_get(dst->adapter);
    u32 pitch, off;
    if (video_work(a, b->target, &pitch, &off)) return OS32_ERR_NOSYS;
    return gfx2_heap_free(&a->heap, off);
}

int he_video_emit(const struct gfx2_exec *ex)
{
    const struct gfx2_ext *x = ex->ext;
    const GFX2_VideoBlit *b = (const void *)x->rec;
    const struct gfx2_surf *src = x->ref[b->f.p[0].sid - 1].s;
    const struct gfx2_surf *dst = x->ref[b->dst.sid - 1].s;
    GXRect r = b->src, t = b->target;
    struct gfx2_rect c = ex->clip;
    bool nv = b->f.fmt == GFX2_VIDEO_FMT_NV12;
    struct he_cmd cmd = {.op = HE_VIDEO_BLIT, .fmt = b->f.fmt, .flags = HE_CENTER,
        .src = he_surf_pa(src) + r.y * src->pitch + r.x * (nv ? 1 : 2),
        .sp = src->pitch, .sw = r.w, .sh = r.h, .w = t.w, .h = t.h};
    if (b->filter == GFX2_VIDEO_FILTER_BILINEAR) cmd.flags |= HE_FILTER;
    if (nv) {
        const struct gfx2_surf *uv = x->ref[b->f.p[1].sid - 1].s;
        cmd.aux = he_surf_pa(uv) + r.y / 2 * uv->pitch + r.x;
        cmd.arg = uv->pitch;
    }
    if (direct(dst, t, c)) {
        cmd.dst = he_surf_pa(dst) + t.y * dst->pitch + t.x * 4;
        cmd.dp = dst->pitch;
        return he_send(cmd);
    }

    struct gfx2_adapter *a = gfx2_adapter_get(dst->adapter);
    u32 off;
    int rc = video_work(a, t, &cmd.dp, &off);
    if (rc) return rc;
    cmd.dst = he_vram + off;
    rc = he_send(cmd);
    if (!rc) {
        bool index = dst->fmt == GFX2_FMT_INDEX8;
        struct he_cmd copy = {.op = index ? HE_COPY_INDEX8 : HE_COPY, .flags = index ? HE_PALETTE : 0, .fmt = GFX2_FMT_XRGB8888,
            .src = cmd.dst + (c.y - t.y) * cmd.dp + (c.x - t.x) * 4, .sp = cmd.dp,
            .dst = he_surf_pa(dst) + c.y * dst->pitch + c.x * (index ? 1 : 4),
            .dp = dst->pitch, .w = c.w, .h = c.h};
        if (index) {
            const u32 *pal;
            u32 colors;
            rc = gfx2_session_colors(a, &pal, &colors);
            if (!rc) copy.aux = he_palette_pa(pal);
        }
        if (!rc) rc = he_send(copy);
    }
    gfx2_heap_free(&a->heap, off);
    return rc;
}

struct he_decode {
    u32 version, bytes, action, codec, packet, length, pts_lo, pts_hi;
    struct he_nv12 dst;
    u32 width, height;
};
STATIC_ASSERT(sizeof(struct he_decode) == 64, he_decode_layout);

int he_video_decode(void *ctx, const GFX2_VideoDecode *cmd, const struct gfx2_ext_ref *ref)
{
    enum { HE_VIDEO_DECODE = 36, HE_MPEG1 = 16, HE_MPEG2 = 32 };
    enum { HE_NEED_INPUT = 6, HE_NO_SPACE, HE_END, HE_BAD_DATA };
    static struct he_decode d __attribute__((aligned(64)));
    (void)ctx;
    d = (struct he_decode){.version = 1, .bytes = sizeof(d), .action = cmd->action};
    if (cmd->action == GFX2_VIDEO_START) {
        d.codec = cmd->codec == GFX2_VIDEO_MPEG1 ? HE_MPEG1 : HE_MPEG2;
    } else if (cmd->action == GFX2_VIDEO_INPUT) {
        d.packet = he_surf_pa(ref[cmd->packet.sid - 1].s) + cmd->offset;
        d.length = cmd->length;
    } else if (cmd->action == GFX2_VIDEO_OUTPUT) {
        d.width = cmd->dst.w;
        d.height = cmd->dst.h;
        for (u32 i = 0; i < 2; ++i) {
            const struct gfx2_surf *s = ref[cmd->dst.p[i].sid - 1].s;
            if (s->pool != GFX2_POOL_VRAM && s->pool != GFX2_POOL_SYSMEM)
                return OS32_ERR_NOSYS;
            struct he_plane *p = i ? &d.dst.uv : &d.dst.y;
            *p = (struct he_plane){he_surf_pa(s), s->pitch, (s->h - 1) * s->pitch + d.width};
        }
    }
    switch (he_send_raw((struct he_cmd){.op = HE_VIDEO_DECODE, .src = V2P(&d)})) {
    case HE_OK: return 0;
    case HE_NEED_INPUT: return 1;
    case HE_END: return 2;
    case HE_UNSUPPORTED: return OS32_ERR_NOSYS;
    case HE_BUSY: return OS32_ERR_BUSY;
    case HE_NO_SPACE: return OS32_ERR_NOSPC;
    case HE_BAD_DATA: return OS32_ERR_INVAL;
    default: return OS32_ERR_IO;
    }
}
