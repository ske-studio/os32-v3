#include "../gfx/v2/gx_internal.h"
#include "../../../sdk/include/os32/pc98.h"
#include <string.h>

struct pc98_state {
    u32 height, origin, count;
    PC98Rect previous[PC98_RECT_MAX];
    unsigned char pixels[];
};

static int owner(GX *g, int begin)
{
    int rc = gx_live(g);
    if (rc) return rc;
    if (g->kind != GX_OWNER || g->wm || !g->screen || !!g->pc98 == begin)
        return OS32_ERR_BUSY;
    return 0;
}

static int display(GX *g, u32 op, const void *args, u32 bytes)
{
    return g->api->pc98_display(op, g->screen->desc.sid, (u32)args, bytes);
}

int pc98_begin(GX *g, PC98View *out)
{
    if (!out) return OS32_ERR_INVAL;
    int rc = owner(g, 1);
    if (rc) return rc;
    u32 h = g->screen->desc.h;
    if (g->screen->desc.w != PC98_DISPLAY_WIDTH || (h != 200 && h != 400) ||
        g->session.display_fmt != GFX2_FMT_PLANAR4 || g->head.head)
        return OS32_ERR_NOSYS;
    rc = gx_quiesce(g);
    if (!rc) rc = gfx2_draw_present(g, NULL);
    if (!rc) rc = gx_sync(g);
    if (rc) return rc;

    struct pc98_state *s = gx_alloc_zero(sizeof(*s) + PC98_DISPLAY_ROW_BYTES * h);
    if (!s) return OS32_ERR_NOSPC;
    PC98Begin b = {(u32)s->pixels, PC98_DISPLAY_ROW_BYTES * h, PC98_DISPLAY_WIDTH, h};
    rc = display(g, PC98_BEGIN, &b, sizeof(b));
    if (rc) {
        gx_release(s);
        return rc;
    }
    s->height = h;
    g->pc98 = s;
    *out = (PC98View){s->pixels, PC98_DISPLAY_WIDTH, h};
    return 0;
}

int pc98_present(GX *g, const PC98Rect *rects, u32 count)
{
    int rc = owner(g, 0);
    if (rc) return rc;
    struct pc98_state *s = g->pc98;
    PC98Present p = {(u32)s->pixels, PC98_DISPLAY_ROW_BYTES * s->height, (u32)rects, count,
                     (u32)s->previous, s->count};
    rc = display(g, PC98_PRESENT, &p, sizeof(p));
    if (!rc) {
        if (count) memcpy(s->previous, rects, count * sizeof(*rects));
        s->count = count;
    }
    return rc;
}

int pc98_scroll(GX *g, int delta)
{
    int rc = owner(g, 0);
    if (rc) return rc;
    struct pc98_state *s = g->pc98;
    int h = s->height;
    u32 y = ((int)s->origin + delta % h + h) % h;
    rc = display(g, PC98_SCROLL, &y, sizeof(y));
    if (!rc) s->origin = y;
    return rc;
}

int pc98_raster(GX *g, const PC98Row *rows, u32 count)
{
    int rc = owner(g, 0);
    if (rc) return rc;
    PC98Raster r = {(u32)rows, count};
    return display(g, PC98_RASTER, &r, sizeof(r));
}

int pc98_end(GX *g)
{
    int rc = owner(g, 0);
    if (!rc) rc = display(g, PC98_END, NULL, 0);
    if (!rc) {
        gx_release(g->pc98);
        g->pc98 = NULL;
    }
    return rc;
}
