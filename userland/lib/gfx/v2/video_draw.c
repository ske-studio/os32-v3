#include "gx_internal.h"
#include "os32_gfx2_video.h"
#include <string.h>

static int video_dispatch(GX *g, u32 a, u32 ag, u32 check, const GFX2_ExtHeader *h)
{
    if (!check) {
        int rc = gx_sync(g);
        if (rc) return rc;
    }
    return GX_CALL(g, extended, a, ag, h);
}

int gfx2_video_upload(GX *g, const GFX2_VideoUpload *cmd)
{
    int rc = gx_live(g);
    if (rc) return rc;
    if (!cmd || cmd->check > 1) return OS32_ERR_INVAL;

    GFX2_VideoUpload local = {
        .h = {GFX2_EXT_VIDEO_UPLOAD, sizeof(local)},
        .check = cmd->check, .f = cmd->f
    };
    memcpy(local.in, cmd->in, sizeof(local.in));
    return video_dispatch(g, g->a, g->ag, local.check, &local.h);
}

int gfx2_video_blit(GX *g, GXSurface *dst, const GFX2_VideoBlitArgs *args)
{
    u32 a, ag;
    GFX2_VideoBlit local = {.h = {GFX2_EXT_VIDEO_BLIT, sizeof(local)}};
    int rc = gx_live(g);
    if (rc) return rc;
    rc = gx_bound_identity(dst, &a, &ag, &local.dst.sid, &local.dst.gen);
    if (rc) return rc;
    if (!args || args->check > 1 || dst->gx->owner != g->owner)
        return OS32_ERR_INVAL;

    local.check = args->check;
    local.f = args->f;
    local.src = args->src;
    local.target = args->target;
    local.op = args->op;
    local.filter = args->filter;
    local.correct = args->correct;
    memcpy(local.matrix, args->matrix, sizeof(local.matrix));
    return video_dispatch(g, a, ag, local.check, &local.h);
}
