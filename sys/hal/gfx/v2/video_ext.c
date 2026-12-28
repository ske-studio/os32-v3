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

int gfx2_ext_video_decode(const struct gfx2_ext_caller *c, struct gfx2_adapter *a, const GFX2_ExtHeader *cmd)
{
    GFX2_VideoDecode d;
    if (!copy_caller_bytes(&c->access, cmd, &d, sizeof(d)) ||
        d.h.code != GFX2_EXT_VIDEO_DECODE || d.h.bytes != sizeof(d) ||
        d.action < GFX2_VIDEO_START || d.action > GFX2_VIDEO_RESET ||
        (d.action == GFX2_VIDEO_START ? d.codec != GFX2_VIDEO_MPEG1 && d.codec != GFX2_VIDEO_MPEG2
                                     : d.codec != 0))
        return OS32_ERR_INVAL;
    if (!a->be->decode) return OS32_ERR_NOSYS;

    struct gfx2_ext_ref ref[2];
    u32 n = 0;
    int rc;
    if (d.action == GFX2_VIDEO_INPUT) {
        struct gfx2_surf *s = gfx2_surf_get(d.packet.sid, c->access.owner, &rc);
        if (!s) return rc;
        if (s->gen != d.packet.gen) return OS32_ERR_STALE;
        if ((s->flags & GFX2_SF_ALIAS) || s->adapter != a->index ||
            s->shape != GFX2_SHAPE_BUFFER || s->pool != GFX2_POOL_SYSMEM ||
            !d.length || d.length > 4 * 1024 * 1024 ||
            d.offset > s->bytes || d.length > s->bytes - d.offset)
            return OS32_ERR_INVAL;
        if (s->state == GFX2_ST_LOCKED_RO || s->state == GFX2_ST_LOCKED_RW)
            return OS32_ERR_BUSY;
        if (s->state != GFX2_ST_IDLE) return OS32_ERR_STALE;
        ref[0] = (struct gfx2_ext_ref){.s = s, .access = GFX2_CPU_R};
        d.packet.sid = n = 1;
    } else if (d.action == GFX2_VIDEO_OUTPUT) {
        struct video_plan plan;
        if (d.dst.fmt != GFX2_VIDEO_FMT_NV12) return OS32_ERR_INVAL;
        rc = video_plan_input(a->index, a->gen, &c->access, &d.dst, &plan);
        if (rc) return rc;
        for (n = 0; n < 2; ++n) {
            struct gfx2_surf *s = plan.plane[n].s;
            if (s->scan_ref) return OS32_ERR_BUSY;
            ref[n] = (struct gfx2_ext_ref){.s = s, .access = GFX2_CPU_W};
            d.dst.p[n].sid = n + 1;
        }
    }

    u32 begun = 0;
    for (; begun < n; ++begun) {
        rc = video_begin(ref[begun].s, ref[begun].access);
        if (rc) goto end;
    }
    rc = a->be->decode(a->ctx, &d, ref);
end:
    for (u32 i = 0; i < begun; ++i)
        gfx2_cpu_end(ref[i].s, ref[i].access, NULL);
    return rc;
}
