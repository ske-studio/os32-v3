/* GFX_LIB2_D4 §2. Resolve the whole frame before checking upload ranges. */
#include "video.h"
#include "lib/gfx2_video.h"
#include "kstring.h"

static enum video_path plane_path(const struct gfx2_surf *s)
{
    if (s->flags & GFX2_SF_KEEP) return VIDEO_NONE;
    if (s->kva) return VIDEO_KVA;
    return gfx2_cpu_visible(s) ? VIDEO_AS_MAP : VIDEO_NONE;
}

static int unused_plane(u32 fmt, u32 i)
{
    return i && (fmt <= GFX2_VIDEO_FMT_UYVY || (fmt == GFX2_VIDEO_FMT_NV12 && i == 2));
}

int video_plan_input(u32 a, u32 ag, const struct caller_access *caller,
                     const GFX2_VideoFrame *f, struct video_plan *out)
{
    struct gfx2_video_plane cell[3];
    if (f->fmt < GFX2_VIDEO_FMT_YUY2 || f->fmt > GFX2_VIDEO_FMT_NV12 ||
        !f->w || f->w > U16_MAX || !f->h || f->h > U16_MAX)
        return OS32_ERR_INVAL;
    for (u32 i = 1; i < 3; i++)
        if (unused_plane(f->fmt, i) && (f->p[i].sid || f->p[i].gen))
            return OS32_ERR_INVAL;

    out->n = gfx2_video_planes(f->fmt, f->w, f->h, cell);
    struct gfx2_adapter *adapter = gfx2_adapter_get(a);
    if (!adapter) return OS32_ERR_INVAL;
    if (adapter->gen != ag) return OS32_ERR_STALE;

    out->how = GFX2_HOW_SW;
    for (u32 i = 0; i < out->n; i++) {
        int rc;
        struct gfx2_surf *s = gfx2_surf_get(f->p[i].sid, caller->owner, &rc);
        if (!s) return rc == OS32_ERR_INVAL ? OS32_ERR_BUSY : OS32_ERR_STALE;
        if (s->gen != f->p[i].gen) return OS32_ERR_STALE;
        if ((s->flags & GFX2_SF_ALIAS) || s->adapter != a) return OS32_ERR_INVAL;
        if (s->state == GFX2_ST_LOCKED_RO || s->state == GFX2_ST_LOCKED_RW)
            return OS32_ERR_BUSY;
        if (s->state != GFX2_ST_IDLE) return OS32_ERR_STALE;
        for (u32 j = 0; j < i; j++)
            if (out->plane[j].s == s) return OS32_ERR_INVAL;
        if (s->fmt != cell[i].fmt || s->w != cell[i].w || s->h != cell[i].h)
            return OS32_ERR_INVAL;
        out->plane[i] = (struct video_view){s, cell[i].row_bytes, cell[i].h,
                                            s->pitch, plane_path(s)};
        if (out->plane[i].path == VIDEO_NONE) out->how = GFX2_HOW_NOSUPPORT;
    }
    return 0;
}

int video_plan(const struct video_request *req, struct video_plan *out)
{
    const GFX2_VideoUpload *u = &req->cmd.upload;
    u32 start[3], last[3];
    if (req->code != GFX2_EXT_VIDEO_UPLOAD || u->check > 1) return OS32_ERR_INVAL;
    for (u32 i = 1; i < 3; i++) {
        const GFX2_VideoInput *in = &u->in[i];
        if (unused_plane(u->f.fmt, i) && (in->base || in->offset || in->pitch || in->bytes))
            return OS32_ERR_INVAL;
    }
    int rc = video_plan_input(req->a, req->ag, &req->caller, &u->f, out);
    if (rc) return rc;
    for (u32 i = 0; i < out->n; i++)
        if (out->plane[i].s->scan_ref) return OS32_ERR_BUSY;

    for (u32 i = 0; i < out->n; i++) {
        const struct video_view *v = &out->plane[i];
        const GFX2_VideoInput *in = &u->in[i];
        unsigned long long end = in->offset + (v->rows - 1ULL) * in->pitch + v->row_bytes;
        if (!in->base || v->row_bytes > in->pitch || end > in->bytes ||
            in->base + end - 1 > U32_MAX) return OS32_ERR_INVAL;
        start[i] = in->base + in->offset;
        last[i] = in->base + end - 1;
    }
    /* Reject overlap with any destination map, including its page padding. */
    for (u32 i = 0; i < out->n; i++) {
        const struct gfx2_surf *s = out->plane[i].s;
        if (!s->map_as) continue;
        unsigned long long end = s->map_va + (unsigned long long)s->map_npages * PAGE_SIZE;
        for (u32 j = 0; j < out->n; j++)
            if (start[j] < end && last[j] >= s->map_va) return OS32_ERR_INVAL;
    }
    for (u32 i = 0; i < out->n; i++) {
        const struct video_view *v = &out->plane[i];
        for (u32 row = 0; row < v->rows; row++) {
            u32 va = start[i] + row * u->in[i].pitch;
            if (!check_caller_read_range(&req->caller, (const void *)(uptr)va, v->row_bytes))
                return OS32_ERR_INVAL;
        }
    }
    return 0;
}

int video_begin(struct gfx2_surf *s, u32 access)
{
    int rc = gfx2_cpu_begin(s, access, GFX2_VIDEO_DL_US);
    return rc && rc != OS32_ERR_STALE ? OS32_ERR_IO : rc;
}

int video_bytes(const struct caller_access *caller, const struct video_view *v,
                u32 write, u32 row, u32 off, u8 *buf, u32 len)
{
    /* The planner already checked ownership and CPU visibility. */
    (void)caller;
    u8 *base = v->path == VIDEO_KVA ? v->s->kva : (u8 *)(uptr)v->s->map_va;
    u8 *p = base + row * v->pitch + off;
    if (write) kmemcpy(p, buf, len);
    else kmemcpy(buf, p, len);
    return 0;
}
