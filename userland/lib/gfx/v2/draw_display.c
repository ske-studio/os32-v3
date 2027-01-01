/* Display control for full-screen drawing. */
#include "gx_internal.h"

/* WmGfx has no flip, vblank, gamma or DPMS entries. */
static int display_owner(GX *g)
{
    int rc = gx_live(g);
    if (rc) return rc;
    return gx_exclusive(g) || g->kind != GX_OWNER || g->wm ? OS32_ERR_BUSY : 0;
}

int gfx2_draw_vblank(GX *g, u32 head)
{
    int rc = gx_live(g);
    if (rc) return rc;
    if (head >= 2) return OS32_ERR_INVAL;
    if (g->wm) return OS32_ERR_NOSYS;
    for (;;) {
        u32 seen;
        rc = g->api->gfx2_vblank_wait(g->a, head, g->vbl[head], 1000, &seen);
        if (rc) return rc;
        g->vbl[head] = seen;
        if (g->vbl_ok[head]) return 0;
        g->vbl_ok[head] = 1;
    }
}

int gfx2_draw_flip(GX *g, GXSurface *next)
{
    int rc = display_owner(g);
    if (rc) return rc;
    if (next) {
        rc = gx_surface_live(next);
        if (rc) return rc;
        if (next->gx->owner != g) return OS32_ERR_INVAL;
    } else if (!g->flip_home) return 0;
    rc = gx_sync(g);
    if (rc) return rc;
    int first = !g->flip_home;
    if (first) g->flip_home = g->head.scanout_sid;
    u32 sid = next ? next->desc.sid : g->flip_home;
    /* The first vblank wait may return at once with an older count. */
    for (int i = 0; i < 3; i++) {
        rc = g->api->gfx2_flip(g->a, g->head.head, sid, GFX2_FLIP_VBLANK, 1000);
        if (rc == OS32_ERR_AGAIN) rc = 0;
        if (rc != OS32_ERR_BUSY || i == 2) break;
        (void)gfx2_draw_vblank(g, g->head.head);
    }
    if (first && rc) g->flip_home = 0;
    if (rc || next) return rc;
    g->vbl_ok[g->head.head] = 0;    /* the stored count may be old */
    rc = gfx2_draw_vblank(g, g->head.head);
    if (rc) return rc;
    g->flip_home = 0;
    return gfx2_draw_present(g, NULL);
}

int gfx2_draw_gamma(GX *g, u32 head, const u16 *rgb768)
{
    int rc = display_owner(g);
    if (rc) return rc;
    if (!rgb768 || head >= 2) return OS32_ERR_INVAL;
    rc = g->api->gfx2_gamma(g->a, head, rgb768);
    if (!rc) g->gamma_set |= 1u << head;
    return rc;
}

int gfx2_draw_dpms(GX *g, u32 head, u32 state)
{
    int rc = display_owner(g);
    if (rc) return rc;
    if (head >= 2 || state > 3) return OS32_ERR_INVAL;
    rc = g->api->gfx2_dpms(g->a, head, state);
    if (!rc) {
        if (state) g->dpms_set |= 1u << head;
        else g->dpms_set &= ~(1u << head);
    }
    return rc;
}

int gfx2_draw_scroll(GX *g, int top)
{
    if (gx_exclusive(g)) return OS32_ERR_BUSY;
    int rc = gx_live(g);
    if (rc) return rc;
    if (g->kind != GX_OWNER || g->wm) return OS32_ERR_BUSY;
    if (top < GFX2_DRAW_SCROLL_OFF || top >= (int)g->screen->desc.h) return OS32_ERR_INVAL;
    rc = gx_sync(g);
    return rc ? rc : g->api->gfx2_flip(g->a, g->head.head, g->screen->desc.sid,
                                       GFX2_FLIP_VBLANK | GFX2_FLIP_ROW(top), 1000);
}
