#include "os32api.h"
#include "os32_gfx2_video.h"
#include "lib/gfx2_video.h"

extern KernelAPI *kapi;

int gfx2_video_create(u32 a, u32 ag, u32 fmt, u32 w, u32 h, u32 pool, GFX2_VideoAllocation *out)
{
    struct gfx2_video_plane planes[3];
    u32 cur;
    if ((pool != GFX2_POOL_SYSMEM && pool != GFX2_POOL_VRAM && pool != GFX2_POOL_GART) ||
        !out || fmt < GFX2_VIDEO_FMT_YUY2 || fmt > GFX2_VIDEO_FMT_NV12 ||
        !w || w > 65535 || !h || h > 65535) return OS32_ERR_INVAL;

    unsigned count = gfx2_video_planes(fmt, w, h, planes);
    int rc = kapi->gfx2_adapter_gen(a, &cur);
    if (rc < 0) return rc;
    if (cur != ag) return OS32_ERR_STALE;

    GFX2_VideoAllocation alloc = { .a = a, .ag = ag,
                                   .frame = { .fmt = fmt, .w = w, .h = h } };
    for (unsigned i = 0; i < count; ++i) {
        GFX2_VideoRef *ref = &alloc.frame.p[i];
        GFX2_SurfaceDesc desc;
        rc = kapi->gfx2_surface_create(a, planes[i].w, planes[i].h, planes[i].fmt,
                                       pool, pool != GFX2_POOL_SYSMEM ? GFX2_USE_TEXTURE : GFX2_USE_STAGING, &ref->sid);
        if (rc < 0) {
            ref->sid = 0;
            break;
        }
        rc = kapi->gfx2_surface_desc(ref->sid, &desc);
        if (rc < 0) {
            /* No generation yet. Return this fresh sid before the older refs. */
            (void)kapi->gfx2_surface_free(ref->sid);
            ref->sid = 0;
            break;
        }
        ref->gen = desc.gen;
    }
    if (rc < 0) {
        (void)gfx2_video_free(a, ag, &alloc);
        return rc;
    }
    *out = alloc;
    return 0;
}

int gfx2_video_free(u32 a, u32 ag, GFX2_VideoAllocation *inout)
{
    if (!inout || a != inout->a || ag != inout->ag) return OS32_ERR_INVAL;
    int first = 0;
    for (int i = 2; i >= 0; --i) {
        GFX2_VideoRef *ref = &inout->frame.p[i];
        if (!ref->sid) continue;
        u32 gone = 0;
        int rc = kapi->gfx2_surface_free_ref(inout->a, inout->ag, ref->sid, ref->gen, &gone);
        if (gone) *ref = (GFX2_VideoRef){0};
        if (rc < 0 && !first) first = rc;
    }
    return first;
}
