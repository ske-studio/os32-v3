#include "hal_emu.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "sys/hal/gfx/v2/layer_private.h"

enum { HE_CURSOR_IMAGE = 20, HE_CURSOR_MOVE, HE_CURSOR_SHOW, HE_OVERLAY = 29, HE_OVERLAY_OFF };
enum { HE_DSTKEY = 2, HE_FILTER = 8 };
#define CURSOR_RES ((void *)1)
#define OVERLAY_RES ((void *)2)

static u32 cursor_pfn;

static void bind(void *provider, u32 head, void *ctx, struct layer_head *h) {}
static void unbind(void *ctx) {}
static void release(void *ctx, struct layer_res *r) {}

static bool plane_ok(const struct gfx2_surf *s)
{
    return s && (s->pool == GFX2_POOL_VRAM || s->pool == GFX2_POOL_SYSMEM) &&
           s->pitch <= 65535;
}

static bool overlay_ok(const struct layer_candidate *c)
{
    const struct layer_video_params *p = &c->params;
    bool nv12 = p->fmt == GFX2_VIDEO_FMT_NV12;
    if (!nv12 && p->fmt != GFX2_VIDEO_FMT_YUY2 && p->fmt != GFX2_VIDEO_FMT_UYVY) return false;
    if (p->filter != GFX2_VIDEO_FILTER_NEAREST && p->filter != GFX2_VIDEO_FILTER_BILINEAR)
        return false;
    if (!c->frame[0]) return true; /* 能力の照会 */
    GXRect s = p->src, t = p->target;
    if (c->box.x != t.x || c->box.y != t.y || c->box.w != t.w || c->box.h != t.h ||
        s.w < 1 || s.w > 4096 || s.h < 1 || s.h > 4096 ||
        t.w < 1 || t.w > 4096 || t.h < 1 || t.h > 4096 ||
        ((s.x | s.w) & 1) || !plane_ok(c->frame[0])) return false;
    if (nv12 && (((s.y | s.h) & 1) || !plane_ok(c->frame[1]))) return false;
    if (!p->key_mode) return true;
    const GfxBackend *be = &gfx_backend_hal_emu;
    for (u32 i = 0; i < be->mode_count; ++i)
        if (be->modes[i].hw_mode == c->mode)
            return be->modes[i].format == GFX_FMT_XRGB8888;
    return false;
}

static int check(void *ctx, const struct layer_candidate *c, u32 *how)
{
    bool hw = c->kind ? c->cursor.n && c->w <= 64 && c->h <= 64 &&
              c->x >= -32768 && c->x <= 32767 && c->y >= -32768 && c->y <= 32767 :
              overlay_ok(c);
    *how = hw ? GFX2_HOW_HW : GFX2_HOW_SW;
    return 0;
}

static int prepare(void *ctx, const struct layer_candidate *c, struct layer_res *r, u32 dl)
{
    r->device_res = c->kind ? CURSOR_RES : OVERLAY_RES;
    return 0;
}

static int overlay(const struct layer_candidate *c)
{
    const struct layer_video_params *p = &c->params;
    GXRect s = p->src, t = p->target;
    bool nv12 = p->fmt == GFX2_VIDEO_FMT_NV12;
    u32 pitch = c->frame[0]->pitch;
    struct he_cmd cmd = {
        .op = HE_OVERLAY, .fmt = p->fmt,
        .flags = HE_CENTER | (p->filter == GFX2_VIDEO_FILTER_BILINEAR ? HE_FILTER : 0),
        .dst = t.x, .dp = t.y, .w = t.w, .h = t.h,
        .src = he_surf_pa(c->frame[0]) + s.y * pitch + s.x * (nv12 ? 1 : 2),
        .sp = pitch, .sw = s.w, .sh = s.h
    };
    if (nv12) {
        cmd.arg = c->frame[1]->pitch;
        cmd.aux = he_surf_pa(c->frame[1]) + s.y / 2 * cmd.arg + s.x;
    }
    if (p->key_mode) {
        cmd.flags |= HE_DSTKEY;
        cmd.bg = p->key & 0xffffff;
    }
    return he_send(cmd);
}

static int display(void *ctx, const struct layer_candidate *c, struct layer_res *r, u32 dl)
{
    r->issued = 1;
    if (!c->kind) return overlay(c);
    if (cursor_pfn != c->cursor.pfn) {
        int rc = he_send((struct he_cmd){.op = HE_CURSOR_IMAGE, .src = c->cursor.pfn << 12,
                         .sp = c->w * 4, .w = c->w, .h = c->h});
        if (rc) return rc;
        cursor_pfn = c->cursor.pfn;
    }
    int rc = he_send((struct he_cmd){.op = HE_CURSOR_MOVE, .sw = c->x, .sh = c->y});
    if (rc) return rc;
    return he_send((struct he_cmd){.op = HE_CURSOR_SHOW, .arg = c->visible});
}

static int stop(void *ctx, struct layer_res *r, u32 dl)
{
    if (r->device_res == OVERLAY_RES) return he_send((struct he_cmd){.op = HE_OVERLAY_OFF});
    cursor_pfn = 0;
    return he_send((struct he_cmd){.op = HE_CURSOR_SHOW, .arg = 0});
}

const struct layer_io he_layers = {
    .bind = bind, .unbind = unbind, .check = check, .prepare = prepare,
    .display = display, .stop = stop, .release = release
};
