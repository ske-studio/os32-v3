#include "extended.h"
#include "video.h"

static int video_run(struct video_request *req, u32 check)
{
    struct video_plan plan;
    int rc = video_plan(req, &plan);
    if (rc) return rc;
    if (check) return (int)plan.how;
    if (req->code == GFX2_EXT_VIDEO_BLIT && (!plan.clip.w || !plan.clip.h)) return 0;
    if (plan.how == GFX2_HOW_NOSUPPORT) return OS32_ERR_NOSYS;
    if (plan.how == GFX2_HOW_HW) {
        u32 how;
        rc = video_blit_hw(req, &plan, 0, &how);
        if (!rc && plan.binding) {
            struct gfx2_rect clip = {plan.clip.x, plan.clip.y, plan.clip.w, plan.clip.h};
            gfx2_dirty_mark(plan.binding, &clip);
        }
        return rc;
    }
    return req->code == GFX2_EXT_VIDEO_UPLOAD ? video_upload(req, &plan) : video_blit(req, &plan);
}

int gfx2_ext_video_upload(const struct gfx2_ext_caller *c, struct gfx2_adapter *a, const GFX2_ExtHeader *cmd)
{
    struct video_request req = {.caller = c->access, .a = a->index, .ag = a->gen,
                                .code = GFX2_EXT_VIDEO_UPLOAD};
    if (!copy_caller_bytes(&c->access, cmd, &req.cmd.upload, sizeof(req.cmd.upload)) ||
        req.cmd.upload.h.code != GFX2_EXT_VIDEO_UPLOAD ||
        req.cmd.upload.h.bytes != sizeof(req.cmd.upload)) return OS32_ERR_INVAL;
    return video_run(&req, req.cmd.upload.check);
}

int gfx2_ext_video_blit(const struct gfx2_ext_caller *c, struct gfx2_adapter *a, const GFX2_ExtHeader *cmd)
{
    struct video_request req = {.caller = c->access, .a = a->index, .ag = a->gen,
                                .code = GFX2_EXT_VIDEO_BLIT};
    if (!copy_caller_bytes(&c->access, cmd, &req.cmd.blit, sizeof(req.cmd.blit)) ||
        req.cmd.blit.h.code != GFX2_EXT_VIDEO_BLIT ||
        req.cmd.blit.h.bytes != sizeof(req.cmd.blit)) return OS32_ERR_INVAL;
    return video_run(&req, req.cmd.blit.check);
}
