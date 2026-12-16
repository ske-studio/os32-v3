#include "gx_internal.h"

int gfx2_draw_cursor_image(GX *g, u32 head, const GXSurface *image)
{
    if (gx_exclusive(g)) return OS32_ERR_BUSY;
    int rc = gx_live(g);
    if (rc) return rc;
    if (!image || image->screen) return OS32_ERR_INVAL;
    rc = gx_surface_live((GXSurface *)image);
    if (rc) return rc;
    if (image->gx->owner != g->owner) return OS32_ERR_INVAL;
    rc = gx_sync(g);
    if (rc) return rc;
    return GX_CALL(g, cursor_image, g->a, head, image->desc.sid);
}

int gfx2_draw_cursor_move(GX *g, u32 head, int x, int y)
{
    if (gx_exclusive(g)) return OS32_ERR_BUSY;
    int rc = gx_live(g);
    if (rc) return rc;
    return GX_CALL(g, cursor_move, g->a, head, x, y);
}

int gfx2_draw_cursor_show(GX *g, u32 head, u32 show)
{
    if (gx_exclusive(g)) return OS32_ERR_BUSY;
    int rc = gx_live(g);
    if (rc) return rc;
    return GX_CALL(g, cursor_show, g->a, head, show);
}
