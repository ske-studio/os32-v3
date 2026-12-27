#include "overlay.h"
#include "extended.h"
#include "lib/gfx2_video.h"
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
    for (u32 i = 0; i < 3; ++i)
        if (s->frame[i]) gfx2_scan_ref_put(s->frame[i]);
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

static struct layer_candidate candidate(const GFX2_VideoOverlaySet *s)
{
    return (struct layer_candidate){.visible = 1, .box = s->target, .w = s->f.w, .h = s->f.h,
        .params = {s->src, s->target, s->filter, s->key_mode, s->key, s->f.fmt}};
}

int overlay_route(struct layer_head *h, const GFX2_VideoOverlaySet *s,
                  const struct video_plan *p, u32 *how, u32 *blit)
{
    *blit = 0;
    *how = GFX2_HOW_NOSUPPORT;
    if (!h) return 0;
    if (!s) {
        *how = h->current[0].how == GFX2_HOW_HW ? GFX2_HOW_HW : GFX2_HOW_SW;
        return 0;
    }
    struct layer_candidate c = candidate(s);
    c.mode = h->bind->mode_id;
    c.colors = &h->colors;
    c.box = c.clip = layer_clip(h, c.box);
    if (p && h->io && (!p->n || c.box.w)) {
        for (u32 i = 0; i < p->n; ++i) c.frame[i] = p->plane[i].s;
        int rc = h->io->check(h->bind_ctx, &c, how);
        if (rc) return rc;
        if (*how == GFX2_HOW_HW) return 0;
    }
    if (p && !overlay_blit_check(h, s, p)) {
        *how = GFX2_HOW_HW;
        *blit = 1;
    } else *how = p ? p->how : GFX2_HOW_SW;
    return 0;
}

static int set_video(const struct caller_access *access, struct gfx2_adapter *a,
                     struct layer_head *h, const GFX2_VideoOverlaySet *s)
{
    GXRect r = s->src, t = s->target;
    if (s->key_mode > 1 || s->filter < GFX2_VIDEO_FILTER_NEAREST || s->filter > GFX2_VIDEO_FILTER_BICUBIC ||
        r.x < 0 || r.y < 0 || r.w <= 0 || r.h <= 0 ||
        (long long)r.x + r.w > s->f.w || (long long)r.y + r.h > s->f.h ||
        t.w <= 0 || t.h <= 0 || (u32)t.w > U16_MAX || (u32)t.h > U16_MAX) return OS32_ERR_INVAL;
    struct video_plan p;
    int rc = video_plan_input(a->index, a->gen, access, &s->f, &p);
    if (rc) return rc;

    if (p.how == GFX2_HOW_NOSUPPORT && !video_snapshot_check(&p)) p.how = GFX2_HOW_SW;
    struct layer_candidate c = candidate(s);
    rc = overlay_route(h, s, &p, &c.how, &c.blit);
    if (rc) return rc;
    if (c.how == GFX2_HOW_HW && h->current[1].how == GFX2_HOW_SW &&
        overlay_overlap(layer_clip(h, t), h->current[1].box)) {
        c.how = p.how;
        c.blit = 0;
    }
    if (s->check) return c.how;
    if (!h) return OS32_ERR_NOSYS;

    struct overlay_state *next = kzalloc(sizeof(*next));
    if (!next) return OS32_ERR_NOSPC;
    next->owner = access->owner;
    next->image = (struct video_read_view){.fmt = s->f.fmt, .w = s->f.w, .h = s->f.h,
        .n = p.n, .alloc_owner = LEDGER_OWNER_KERNEL};
    for (u32 i = 0; i < p.n; ++i) next->image.live[i] = p.plane[i];
    next->blit = (GFX2_VideoBlit){.h = {GFX2_EXT_VIDEO_BLIT, sizeof(next->blit)},
        .f = s->f, .src = r, .target = t, .op = GFX2_VIDEO_OP_BLIT, .filter = s->filter};
    if (c.how == GFX2_HOW_HW) {
        for (u32 i = 0; i < p.n; ++i) {
            struct gfx2_surf *plane = p.plane[i].s;
            rc = c.blit ? 0 : gfx2_fence_wait_k(a, plane->last_write, GFX2_VIDEO_DL_US);
            if (rc) {
                overlay_drop(next);
                return rc;
            }
            gfx2_scan_ref_get(plane);
            c.frame[i] = next->frame[i] = plane;
        }
    } else {
        rc = video_snapshot_frames(&next->image);
        if (rc) {
            overlay_drop(next);
            return rc;
        }
    }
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
    u32 how, blit;
    overlay_route(h, NULL, NULL, &how, &blit);
    if (check) return how;
    if (!how) return OS32_ERR_NOSYS;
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
    u32 formats = a->provider ? a->provider->overlay_fmt : 0;
    out->hw = off || basic ? formats != 0 :
        ((formats >> fmt) & 1) && ((a->provider->overlay_filter >> filter) & 1);
    for (u32 i = 0; i < a->heads; ++i) {
        struct layer_head *h = a->head[i].binding.layers;
        if (!attached(a, i) || !h) continue;
        out->now_sw = out->exact = 1;
        struct video_plan probe = {.how = GFX2_HOW_SW};
        for (u32 j = 0; j < (basic ? 15u : 1u); ++j) {
            GFX2_VideoOverlaySet set = {.head = i, .f.fmt = basic ? j / 3 + 1 : fmt,
                .filter = basic ? j % 3 + 1 : filter};
            u32 how, blit;
            if (!overlay_route(h, off ? NULL : &set, &probe, &how, &blit) && how == GFX2_HOW_HW)
                out->now_hw = 1;
        }
    }
    return 0;
}

static int overlay_blit(struct layer_head *h, GFX2_VideoOverlaySet rec,
                        struct gfx2_surf *const frame[3], const struct gfx2_rect *clip)
{
    if (!h->bind->backing) return OS32_ERR_NOSYS;
    struct gfx2_adapter *a = gfx2_adapter_get(h->a);
    u32 sid = a->head[h->head].scan_sid;
    struct gfx2_surf *front = sid ? &gfx2_surfs[sid % GFX2_MAX_SURFACES] :
                              gfx2_find_alias(a->index, h->head, GFX2_ROLE_DISPLAY);
    if (!front) return OS32_ERR_NOSYS;
    rec.h = (GFX2_ExtHeader){GFX2_EXT_OVERLAY_SET, sizeof(rec)};
    rec.check = 0;
    struct gfx2_ext_ref ref[5] = {
        [3] = {.s = front, .access = GFX2_CPU_W},
        [4] = {.s = h->bind->backing, .access = GFX2_CPU_R}
    };
    for (u32 i = 0; i < 3; ++i) {
        ref[i].s = frame[i] ? frame[i] : frame[0];
        ref[i].access = GFX2_CPU_R;
        rec.f.p[i].sid = frame[i] ? i + 1 : 0;
    }
    u32 how;
    int rc = gfx2_ext_single(a, &rec.h, ref, 5, clip, !clip, &how);
    if (rc || clip) return rc;
    return how == GFX2_HOW_HW ? 0 : OS32_ERR_NOSYS;
}

int overlay_blit_check(struct layer_head *h, const GFX2_VideoOverlaySet *s,
                       const struct video_plan *p)
{
    struct gfx2_surf *frame[3] = {0}, probe[3];
    GFX2_VideoOverlaySet rec = *s;
    if (p->n) {
        for (u32 i = 0; i < p->n; ++i) frame[i] = p->plane[i].s;
    } else {
        struct gfx2_video_plane cell[3];
        u32 n = gfx2_video_planes(s->f.fmt, 64, 64, cell);
        for (u32 i = 0; i < n; ++i) {
            gfx2_probe_surf(gfx2_adapter_get(h->a), cell[i].fmt, cell[i].w, cell[i].h, &probe[i]);
            frame[i] = &probe[i];
        }
        rec.f.w = rec.f.h = 64;
        rec.src = (GXRect){0, 0, 64, 64};
        rec.target = (GXRect){0, 0, 128, 128};
    }
    return overlay_blit(h, rec, frame, NULL);
}

int overlay_blit_emit(struct layer_head *h, const struct layer_candidate *c, const GXRect *r)
{
    GXRect b = c->clip;
    int x = r->x > b.x ? r->x : b.x, y = r->y > b.y ? r->y : b.y;
    int right = r->x + r->w, bottom = r->y + r->h;
    if (right > b.x + b.w) right = b.x + b.w;
    if (bottom > b.y + b.h) bottom = b.y + b.h;
    if (right <= x || bottom <= y) return 0;
    struct gfx2_rect clip = {x, y, right - x, bottom - y};
    const struct layer_video_params *v = &c->params;
    GFX2_VideoOverlaySet rec = {.head = h->head, .src = v->src, .target = v->target,
        .filter = v->filter, .key_mode = v->key_mode, .key = v->key,
        .f = {.fmt = v->fmt, .w = c->w, .h = c->h}};
    return overlay_blit(h, rec, c->frame, &clip);
}
