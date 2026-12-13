#include "video.h"

int video_upload(const struct video_request *req, const struct video_plan *plan)
{
    /* Finish every wait before changing the first plane. */
    for (u32 i = 0; i < plan->n; i++) {
        int rc = video_begin(plan->plane[i].s, GFX2_CPU_W);
        if (rc) return rc;
    }

    for (u32 i = 0; i < plan->n; i++) {
        const struct video_view *v = &plan->plane[i];
        const GFX2_VideoInput *in = &req->cmd.upload.in[i];
        const struct gfx2_rect full = {0, 0, v->s->w, v->s->h};
        for (u32 row = 0; row < v->rows; row++) {
            u32 va = in->base + in->offset + row * in->pitch;
            video_bytes(&req->caller, v, 1, row, 0, (u8 *)(uptr)va, v->row_bytes);
        }
        gfx2_cpu_end(v->s, GFX2_CPU_W, &full);
    }
    return 0;
}
