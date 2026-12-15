#ifndef GFX2_OVERLAY_H
#define GFX2_OVERLAY_H
#include "video.h"

struct overlay_state {
    struct video_read_view image;
    GFX2_VideoBlit blit;
    u32 owner;
};

int gfx2_overlay_command(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *);
int gfx2_overlay_caps(const struct gfx2_ext_caller *, struct gfx2_adapter *, u32, GFX2_ExtCaps *);
int overlay_drop(struct overlay_state *);
#endif
