#ifndef GFX2_OVERLAY_H
#define GFX2_OVERLAY_H
#include "video.h"

struct overlay_state {
    struct video_read_view image;
    GFX2_VideoBlit blit;
    struct gfx2_surf *frame[3];
    u32 owner;
};

int gfx2_overlay_command(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *);
int gfx2_overlay_caps(const struct gfx2_ext_caller *, struct gfx2_adapter *, u32, GFX2_ExtCaps *);
int overlay_drop(struct overlay_state *);
static inline int overlay_overlap(GXRect a, GXRect b)
{
    return a.x < b.x + b.w && b.x < a.x + a.w &&
           a.y < b.y + b.h && b.y < a.y + a.h;
}

#endif
