#include "overlay.h"
#include "extended.h"
#include "layer_private.h"
#include "display_provider.h"
#include "gfx_policy.h"
#include "exec_caller_contract.h"
#include "kmalloc.h"
#include "paging.h"

static int attached(struct gfx2_adapter *a, u32 head)
{
    GFX2_HeadInfo info;
    return head < a->heads && !a->be->enum_head(a->ctx, head, &info) && info.attached;
}

int overlay_drop(struct overlay_state *s)
{
    if (!s) return 0;
    int rc = video_drop_snapshot(&s->image);
    kfree(s);
    return rc;
}

static int replace(struct layer_head *h, struct overlay_state *s, struct layer_candidate *c)
{
    int rc = layer_set(h, 0, c, GFX2_VIDEO_DL_US);
    if (rc) {
        overlay_drop(s);
        return rc;
    }
    struct overlay_state *old = h->overlay;
    h->overlay = s;
    return overlay_drop(old);
}

static int set_video(const struct caller_access *access, struct gfx2_adapter *a,
                     struct layer_head *h, const GFX2_VideoOverlaySet *s)
{
    GXRect r = s->src, t = s->target;
    if (s->filter < GFX2_VIDEO_FILTER_NEAREST || s->filter > GFX2_VIDEO_FILTER_BICUBIC ||
        r.x < 0 || r.y < 0 || r.w <= 0 || r.h <= 0 ||
        (long long)r.x + r.w > s->f.w || (long long)r.y + r.h > s->f.h ||
        t.w <= 0 || t.h <= 0 || (u32)t.w > U16_MAX || (u32)t.h > U16_MAX) return OS32_ERR_INVAL;
    struct video_plan p;
    int rc = video_plan_input(a->index, a->gen, access, &s->f, &p);
    if (rc) return rc;

    struct layer_candidate c = {.visible = 1, .box = t, .params = {r, t, s->filter}};
    if (s->check) {
        if (!h || !p.how) return GFX2_HOW_NOSUPPORT;
        c.mode = h->bind->mode_id;
        c.box = c.clip = layer_clip(h, t);
        if (h->io && c.box.w) {
            struct video_read_view view = {.fmt = s->f.fmt, .w = s->f.w, .h = s->f.h};
            c.video = &view;
            u32 how;
            rc = h->io->check(h->bind_ctx, &c, &how);
            if (rc) return rc;
        }
        // Even a dedicated RV16 plane requires CPU conversion.
        return GFX2_HOW_SW;
    }

    u32 begun = 0;
    struct overlay_state *next = NULL;
    for (; begun < p.n; ++begun)
        if (video_begin(p.plane[begun].s, GFX2_CPU_R)) break;
    if (begun != p.n) rc = OS32_ERR_IO;
    else if (!h || !p.how) rc = OS32_ERR_NOSYS;
    else {
        next = kzalloc(sizeof(*next));
        rc = next ? video_snapshot_fill(&p, &s->f, LEDGER_OWNER_KERNEL, &next->image)
                  : OS32_ERR_NOSPC;
    }
    for (u32 i = 0; i < begun; ++i) gfx2_cpu_end(p.plane[i].s, GFX2_CPU_R, NULL);
    if (rc) {
        overlay_drop(next);
        return rc;
    }
    next->owner = access->owner;
    next->blit = (GFX2_VideoBlit){.h = {GFX2_EXT_VIDEO_BLIT, sizeof(next->blit)},
        .f = s->f, .src = r, .target = t, .op = GFX2_VIDEO_OP_BLIT, .filter = s->filter};
    c.video = &next->image;
    return replace(h, next, &c);
}

int gfx2_overlay_command(const struct gfx2_ext_caller *caller, struct gfx2_adapter *a,
                         const GFX2_ExtHeader *cmd)
{
    if (display_busy(0)) return OS32_ERR_BUSY;
    GFX2_ExtHeader header;
    GFX2_VideoOverlaySet set;
    GFX2_VideoOverlayOff off;
    const struct caller_access *access = &caller->access;
    if (!copy_caller_bytes(access, cmd, &header, sizeof(header))) return OS32_ERR_INVAL;
    int setting = header.code == GFX2_EXT_OVERLAY_SET;
    u32 bytes = setting ? sizeof(set) : sizeof(off);
    if (header.bytes != bytes || (!setting && header.code != GFX2_EXT_OVERLAY_OFF) ||
        !copy_caller_bytes(access, cmd, setting ? (void *)&set : (void *)&off, bytes))
        return OS32_ERR_INVAL;
    u32 check = setting ? set.check : off.check;
    u32 head = setting ? set.head : off.head;
    if (check > 1 || !attached(a, head)) return OS32_ERR_INVAL;
    if (access->app_id != gfx_screen_owner() || !DISPLAY_V1_PRESENT_OK()) return OS32_ERR_BUSY;
    struct layer_head *h = a->head[head].binding.layers;
    if (setting) return set_video(access, a, h, &set);
    if (!h) return check ? (int)GFX2_HOW_NOSUPPORT : OS32_ERR_NOSYS;
    if (check) return h->current[0].how == GFX2_HOW_HW ? GFX2_HOW_HW : GFX2_HOW_SW;
    return h->overlay ? replace(h, NULL, &(struct layer_candidate){0}) : 0;
}

int gfx2_overlay_caps(const struct gfx2_ext_caller *caller, struct gfx2_adapter *a,
                      u32 code, GFX2_ExtCaps *out)
{
    (void)caller;
    int off = code == GFX2_EXT_OVERLAY_OFF;
    int basic = code == GFX2_EXT_OVERLAY_SET;
    u32 fmt = (code >> 4) & 15, filter = code & 15;
    if (!off && !basic && (!fmt || fmt > 5 || !filter || filter > 3 ||
        code != GFX2_VIDEO_CAP(4, fmt, filter))) return OS32_ERR_INVAL;
    u32 hw = a->provider ? a->provider->overlay_hw : 0;
    out->hw = off ? (hw >> 1) & 1 : (basic || (fmt == 1 && filter == 1)) && (hw & 1);
    for (u32 i = 0; i < a->heads; ++i) {
        struct layer_head *h = a->head[i].binding.layers;
        if (!attached(a, i) || !h) continue;
        out->now_sw = out->exact = 1;
        if (!h->io) continue;
        for (u32 j = 0; j < (basic ? 15u : 1u); ++j) {
            struct video_read_view v = {.fmt = basic ? j / 3 + 1 : fmt};
            struct layer_candidate c = {.mode = h->bind->mode_id, .visible = !off,
                .video = off ? NULL : &v, .params.filter = off ? 0 : basic ? j % 3 + 1 : filter};
            u32 how;
            if (!h->io->check(h->bind_ctx, &c, &how) && how == GFX2_HOW_HW)
                out->now_hw = 1;
        }
    }
    return 0;
}
