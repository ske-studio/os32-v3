/* D4 S-I-4. Only the packed copy survives the synchronous read. */
#include "video.h"
#include "platform_gfx_init.h"
#include "paging.h"

/* The caller has resolved the frame and waited for all preceding writes. */
int video_snapshot_fill(const struct video_plan *p, const GFX2_VideoFrame *f,
                        u32 layer_owner, struct video_read_view *out)
{
    unsigned long long bytes = 0;
    for (u32 i = 0; i < p->n; i++) {
        const struct video_view *v = &p->plane[i];
        if (v->path == VIDEO_NONE) return OS32_ERR_NOSYS;
        bytes += (unsigned long long)v->row_bytes * v->rows;
    }
    unsigned long long pages = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    u32 pfn;
    if (pages > S32_MAX ||
        !pgalloc_alloc_n_owner(layer_owner, (int)pages, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               platform_gfx_surface_end(), LEDGER_BOTTOM_UP, &pfn))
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
        for (u32 row = 0; row < v->rows; row++) {
            video_bytes(NULL, v, 0, row, 0, dst, v->row_bytes);
            dst += v->row_bytes;
        }
    }
    *out = view;
    return 0;
}

int video_snapshot(u32 a, u32 ag, const struct caller_access *caller,
                   const GFX2_VideoFrame *f, u32 layer_owner, struct video_read_view *out)
{
    struct video_plan p;
    int rc = video_plan_input(a, ag, caller, f, &p);
    if (rc) return rc;
    u32 begun = 0;
    for (; begun < p.n; begun++) {
        rc = video_begin(p.plane[begun].s, GFX2_CPU_R);
        if (rc) break;
    }
    if (!rc) rc = video_snapshot_fill(&p, f, layer_owner, out);
    for (u32 i = 0; i < begun; i++)
        gfx2_cpu_end(p.plane[i].s, GFX2_CPU_R, NULL);
    return rc;
}

int video_drop_snapshot(struct video_read_view *v)
{
    if (!v->npages) return 0;
    int ok = pgalloc_free_n_owner(v->alloc_owner, v->pfn, (int)v->npages);
    *v = (struct video_read_view){0};
    return ok ? 0 : OS32_ERR_IO;
}
