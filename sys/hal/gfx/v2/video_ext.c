#include "extended.h"
#include "video.h"

static int video_run(struct video_request *req, u32 check)
{
    struct video_plan plan;
    int rc = video_plan(req, &plan);
    if (rc) return rc;
    if (check) return (int)plan.how;
    if (plan.how == GFX2_HOW_NOSUPPORT) return OS32_ERR_NOSYS;
    return video_upload(req, &plan);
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
