#include "../internal.h"
#include "api.h"

int gf_display_palette(struct gf_display_context *ctx, u32 first, u32 count,
                       const u8 *rgb)
{
    if (!ctx || !rgb || first >= VIDEO_PALETTE_ENTRIES || !count ||
        count > VIDEO_PALETTE_ENTRIES - first)
        return OS32_ERR_INVAL;

    #ifdef GF_PRODUCTION_MODULE
    if (ctx->display4) {
        struct gf4_ctx *display = ctx->display4;
        int rc = gf4_palette_set(display, 0, first, count, rgb);
        if (display->state) {
            const struct gf4_head_image *head = display->changing ?
                &display->state->next[0] : &display->state->head[0];
            for (u32 i = 0; i < VIDEO_PALETTE_BYTES; ++i)
                ctx->palette[i] = head->palette[i];
        }
        return rc;
    }
    #endif
    return -1;
}
