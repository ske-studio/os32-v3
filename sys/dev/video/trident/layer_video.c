#include "trident_draw.h"
#include "sys/hal/gfx/v2/layer_private.h"

/* V:752-756: newer chips double the line buffer for sources wider than this.
 * The 9682 showed only the left 128 of 640 pixels (TRIDENT_OVERLAY_DESIGN 9). */
#define TRI_VIDEO_LINE 384

/* The 9682 appears to take the reference's shrink value as a magnification
 * (unconfirmed, TRIDENT_OVERLAY_DESIGN 9). */
static bool zoom_ok(u32 src, u32 dst)
{
    return dst < 16 * src && dst >= src;
}

int tri_layer_check(struct trident_device *d, const struct layer_candidate *c, u32 *how)
{
    const struct layer_video_params *p = &c->params;
    const struct gfx2_surf *f = c->frame[0];
    *how = GFX2_HOW_SW;
    if (p->fmt != GFX2_VIDEO_FMT_YUY2 ||
        p->filter != GFX2_VIDEO_FILTER_NEAREST || !d->mode.valid ||
        !(d->mode.features & TRI_CAP_VIDEO)) return 0;
    /* A capability probe has neither dimensions nor a frame. */
    if ((f || c->w) && (!f || !f->kva || p->src.w > TRI_VIDEO_LINE ||
        c->w > 1024 || c->h > 1024 ||
        f->pitch < 2 * c->w || !zoom_ok(p->src.w, p->target.w) ||
        !zoom_ok(p->src.h, p->target.h) || !tri_video_layer_fits(d, c->w, c->h)))
        return 0;
    *how = GFX2_HOW_HW;
    return 0;
}

int tri_layer_prepare(struct trident_device *d, const struct layer_candidate *c,
                      struct layer_res *r)
{
    r->device_res = &d->video;
    return tri_video_layer_open(d, c->w, c->h) ? OS32_ERR_NOSPC : 0;
}

static struct tri_rect video_rect(GXRect b)
{
    return (struct tri_rect){b.x, b.y, b.x + b.w, b.y + b.h};
}

int tri_layer_display(struct trident_device *d, const struct layer_candidate *c,
                      struct layer_res *r)
{
    const struct layer_video_params *p = &c->params;
    const struct gfx2_surf *f = c->frame[0];
    struct tri_rect src = video_rect(p->src), dst = video_rect(p->target);
    if (tri_video_layer_frame(d, f->kva, f->pitch, &src, &dst,
                              p->key_mode ? p->key : 0, !r->issued)) return OS32_ERR_IO;
    r->issued = 1;
    return 0;
}
