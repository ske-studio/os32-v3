/* D4 §2. Wait for every dependency before sampling the first band. */
#include "video.h"
#include "paging.h"
#include "gfx2_sw.h"

int video_blit(const struct video_request *req, struct video_plan *p)
{
    const GFX2_VideoBlit *b = &req->cmd.blit;
    struct video_read_view src = {.fmt=b->f.fmt, .w=b->f.w, .h=b->f.h, .n=p->n,
                                  .alloc_owner=LEDGER_OWNER_KERNEL};
    int snapshot = 0;
    struct gfx2_binding *draw = p->binding;
    for (u32 i = 0; i < p->n; i++) {
        src.live[i] = p->plane[i];
        if (src.live[i].path == VIDEO_NONE) snapshot = 1;
        int rc = video_begin(src.live[i].s, GFX2_CPU_R);
        if (rc) return rc;
    }
    int rc = snapshot ? video_snapshot_frames(&src) : 0;
    if (rc) {
        video_drop_snapshot(&src);
        return rc;
    }
    rc = draw ? gfx2_draw_wait(draw) : video_begin(p->dst.s, GFX2_CPU_W);
    if (rc) {
        video_drop_snapshot(&src);
        return rc == OS32_ERR_STALE ? rc : OS32_ERR_IO;
    }

    struct gfx2_fmt_info fmt;
    gfx2_fmt_info(p->dst_fmt, &fmt);
    u32 argb[GFX2_VIDEO_BAND];
    u8 bytes[4 * GFX2_VIDEO_BAND];
    struct gfx2_rect clip = {p->clip.x, p->clip.y, p->clip.w, p->clip.h};
    for (int y = clip.y; y < clip.y + clip.h; y++) {
        for (int x = clip.x; x < clip.x + clip.w; x += GFX2_VIDEO_BAND) {
            u32 n = clip.x + clip.w - x;
            if (n > GFX2_VIDEO_BAND) n = GFX2_VIDEO_BAND;
            video_sample_row(&req->caller, &src, b, x, y, n, argb);
            for (u32 i = 0; i < n; i++) {
                u32 raw;
                if (p->dst_fmt == GFX2_FMT_INDEX8)
                    raw = gfx2_px_quantize(argb[i], p->pal, p->colors);
                else
                    gfx2_from_argb(p->dst_fmt, argb[i], &raw);
                gfx2_px_write(bytes + i * fmt.cpp, p->dst_fmt, raw);
            }
            u32 pitch = n * fmt.cpp;
            if (draw) {
                struct gfx2_rect band = {x, y, n, 1};
                rc = draw->ops->rows(draw->screen.ctx, 1, &band, bytes, pitch);
                if (rc < 0) {
                    gfx2_adapter_lost(gfx2_adapter_get(req->a), 0);
                    video_drop_snapshot(&src);
                    return OS32_ERR_IO;
                }
                gfx2_dirty_mark(draw, &band);
            } else {
                video_bytes(&req->caller, &p->dst, 1, y, x * fmt.cpp, bytes, pitch);
            }
        }
    }
    for (u32 i = 0; i < p->n; i++) gfx2_cpu_end(src.live[i].s, GFX2_CPU_R, NULL);
    if (!draw) gfx2_cpu_end(p->dst.s, GFX2_CPU_W, &clip);
    return video_drop_snapshot(&src);
}
