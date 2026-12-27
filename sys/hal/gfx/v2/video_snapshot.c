/* D4 S-I-4. Only the packed copy survives the synchronous read. */
#include "video.h"
#include "gfx2_sw.h"
#include "paging.h"

static void snapshot_band(const struct video_view *v, u32 y, u8 *dst,
                          GFX2_Op *op, struct gfx2_exec *ex)
{
    struct gfx2_fmt_info fmt;
    gfx2_fmt_info(v->s->fmt, &fmt);
    u32 rows = v->rows - y;
    if (rows > 64) rows = 64;
    *op = (GFX2_Op){.op = GFX2_OP_READBACK, .rop = GFX2_ROP_SRCCOPY,
        .src = v->s->sid, .sy = y, .sw = v->row_bytes / fmt.cpp, .sh = rows,
        .pitch = v->row_bytes};
    *ex = (struct gfx2_exec){.op = op, .src = v->s, .clip = {0, y, op->sw, rows},
        .cpu = dst, .cpu_pitch = v->row_bytes, .planemask = ~0u >> (32 - 8 * fmt.cpp)};
}

int video_snapshot_check(const struct video_plan *p)
{
    for (u32 i = 0; i < p->n; ++i) {
        const struct video_view *v = &p->plane[i];
        if (v->path != VIDEO_NONE) continue;
        if (v->s->pool != GFX2_POOL_VRAM) return OS32_ERR_NOSYS;
        struct gfx2_adapter *a = gfx2_adapter_get(v->s->adapter);
        GFX2_Op op;
        struct gfx2_exec ex;
        snapshot_band(v, 0, NULL, &op, &ex);
        if (a->be->check(a->ctx, &ex)) return OS32_ERR_NOSYS;
    }
    return 0;
}

/* The caller has resolved the frame and waited for all preceding writes. */
int video_snapshot_fill(const struct video_plan *p, const GFX2_VideoFrame *f,
                        u32 layer_owner, struct video_read_view *out)
{
    if (video_snapshot_check(p)) return OS32_ERR_NOSYS;
    unsigned long long bytes = 0;
    for (u32 i = 0; i < p->n; i++) {
        const struct video_view *v = &p->plane[i];
        bytes += (unsigned long long)v->row_bytes * v->rows;
    }
    unsigned long long pages = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    u32 pfn;
    if (pages > S32_MAX ||
        !pgalloc_alloc_n_owner(layer_owner, (int)pages, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_limit_pfn(), LEDGER_BOTTOM_UP, &pfn))
        return OS32_ERR_NOSPC;

    u8 *dst = (u8 *)P2V(pfn * PAGE_SIZE);
    struct video_read_view view = {
        .fmt = f->fmt, .w = f->w, .h = f->h, .n = p->n,
        .alloc_owner = layer_owner, .pfn = pfn, .npages = (u32)pages
    };
    for (u32 i = 0; i < p->n; i++) {
        const struct video_view *v = &p->plane[i];
        view.live[i] = *v;
        view.snapshot[i] = dst;
        view.pitch[i] = v->row_bytes;
        if (v->path == VIDEO_NONE) {
            struct gfx2_adapter *a = gfx2_adapter_get(v->s->adapter);
            for (u32 y = 0; y < v->rows; ) {
                GFX2_Op op;
                struct gfx2_exec ex;
                snapshot_band(v, y, dst, &op, &ex);
                int rc = a->be->readback(a->ctx, &ex, dst);
                if (rc) {
                    video_drop_snapshot(&view);
                    return rc;
                }
                y += op.sh;
                dst += op.sh * v->row_bytes;
            }
            continue;
        }
        for (u32 row = 0; row < v->rows; row++) {
            video_bytes(NULL, v, 0, row, 0, dst, v->row_bytes);
            dst += v->row_bytes;
        }
    }
    *out = view;
    return 0;
}

static int snapshot_wait(const struct video_plan *p, const GFX2_VideoFrame *f,
                         u32 layer_owner, struct video_read_view *out)
{
    int rc = 0;
    u32 begun = 0;
    for (; begun < p->n; begun++) {
        rc = video_begin(p->plane[begun].s, GFX2_CPU_R);
        if (rc) break;
    }
    if (!rc) rc = video_snapshot_fill(p, f, layer_owner, out);
    for (u32 i = 0; i < begun; i++)
        gfx2_cpu_end(p->plane[i].s, GFX2_CPU_R, NULL);
    return rc;
}

int video_snapshot(u32 a, u32 ag, const struct caller_access *caller,
                   const GFX2_VideoFrame *f, u32 layer_owner, struct video_read_view *out)
{
    struct video_plan p;
    int rc = video_plan_input(a, ag, caller, f, &p);
    if (rc) return rc;
    return snapshot_wait(&p, f, layer_owner, out);
}

int video_snapshot_frames(struct video_read_view *v)
{
    if (v->npages) return 0;
    struct video_plan p = {.n = v->n};
    for (u32 i = 0; i < p.n; ++i) p.plane[i] = v->live[i];
    GFX2_VideoFrame f = {.fmt = v->fmt, .w = v->w, .h = v->h};
    return snapshot_wait(&p, &f, v->alloc_owner, v);
}

int video_drop_snapshot(struct video_read_view *v)
{
    if (!v->npages) return 0;
    int ok = pgalloc_free_n_owner(v->alloc_owner, v->pfn, (int)v->npages);
    *v = (struct video_read_view){0};
    return ok ? 0 : OS32_ERR_IO;
}
