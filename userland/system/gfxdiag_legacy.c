#include "os32api.h"
#include <os32/pc98.h>
#include "../lib/rt/diag_wait.h"

enum { HEIGHT = 400 };

static void output(KernelAPI *api, const char *s)
{
    while (*s) api->shell_putchar(*s++, ATTR_WHITE);
}

static int hold_seconds;

static int stop_at(KernelAPI *api, int step, u32 h, const char *name, int flipped, int wrap)
{
    if (step) {
        output(api, h == HEIGHT ? "400 " : "200 ");
        output(api, name);
        output(api, flipped ? " A4h/A6h=!P/P" : " A4h/A6h=P/!P");
        if (!wrap) output(api, " SAD/SL=0/400,0/0\n");
        else output(api, h == HEIGHT ? " SAD/SL=15960/1,0/399\n" : " SAD/SL=7960/2,0/398\n");
    }
    return diag_wait_key(api, hold_seconds) < 0;
}

static int paint_bands(GXSurface *screen, u32 h)
{
    int rc = 0;
    GXRect bands[] = {
        {0,0,PC98_DISPLAY_WIDTH,h}, {0,0,PC98_DISPLAY_WIDTH,1},
        {0,h-1,PC98_DISPLAY_WIDTH,1}, {80,0,16,h}
    };
    unsigned index[] = {7, 2, 4, 15};
    for (unsigned i = 0; !rc && i < 4; i++)
        rc = gfx2_draw_fill(screen, bands[i], (GXColor){GX_COLOR_INDEX, index[i]});
    return rc;
}

static int probe(KernelAPI *api, GX *g, u32 h, int step, const char **where)
{
    *where = "begin";
    GXSurface *screen;
    int rc = gfx2_draw_screen(g, &screen);
    if (!rc) rc = paint_bands(screen, h);
    PC98View v;
    if (!rc) rc = pc98_begin(g, &v);
    if (rc) return rc;
    if (!v.pixels || v.width != PC98_DISPLAY_WIDTH || v.height != h) rc = 1;
    PC98Rect dot = {0,0,1,1};
    if (!rc) rc = stop_at(api, step, h, *where, 0, 0);
    if (!rc) {
        *where = "dot";
        v.pixels[0] ^= 0x80;
        rc = pc98_present(g, &dot, 1);
    }
    if (!rc) rc = stop_at(api, step, h, *where, 1, 0);
    if (!rc) {
        *where = "wrap";
        rc = pc98_scroll(g, -1);
    }
    if (!rc) rc = stop_at(api, step, h, *where, 1, 1);
    /* Keep the dot and flip twice at the wrapped origin. */
    for (int i = 0; !rc && i < 2; i++) {
        *where = i ? "flip2" : "flip1";
        rc = pc98_present(g, &dot, 1);
        if (!rc) rc = stop_at(api, step, h, *where, i, 1);
    }
    PC98Row rows[] = {{0,15,15,0,0}, {h == HEIGHT ? 399 : 398,15,0,15,0}};
    if (!rc) {
        *where = "raster";
        rc = pc98_raster(g, rows, 2);
        if (rc == OS32_ERR_NOSYS) {
            output(api, h == HEIGHT ? "400 raster NOSYS\n" : "200 raster NOSYS\n");
            rc = 0;
        } else if (!rc && step) {
            rc = stop_at(api, step, h, *where, 1, 1);
        }
    }
    if (!rc) *where = "end";
    int end = pc98_end(g);
    if (rc || end) return rc ? rc : end;
    if (step && stop_at(api, step, h, *where, 0, 0)) return 1;
    *where = "partial";
    GXRect mark = {560,32,16,16};
    rc = gfx2_draw_fill(screen, mark, (GXColor){GX_COLOR_INDEX, 15});
    if (!rc) rc = gfx2_draw_present(g, &mark);
    if (!rc) rc = stop_at(api, step, h, *where, 0, 0);
    if (!rc && step) {
        *where = "full";
        /* The partial present consumed the dirty region. */
        rc = paint_bands(screen, h);
        if (!rc) rc = gfx2_draw_fill(screen, mark, (GXColor){GX_COLOR_INDEX, 15});
        if (!rc) rc = gfx2_draw_present(g, NULL);
        if (!rc) rc = stop_at(api, step, h, *where, 1, 0);
    }
    return rc;
}

static int modes(KernelAPI *api, GX *g, int step, const char **where,
                 int *height, int *last_height)
{
    *where = "adapter";
    int n = api->gfx2_adapter_count();
    if (n < 0) return n;
    for (int a = 0; a < n; a++) {
        GFX2_AdapterInfo info;
        int rc = api->gfx2_adapter_info(a, &info);
        if (rc) return rc;
        if (!(info.flags & GFX2_AF_ACTIVE)) continue;
        *where = "session";
        GFX2_SessionInfo session;
        rc = api->gfx2_session_info(a, &session);
        if (rc) return rc;
        if (session.display_fmt != GFX2_FMT_PLANAR4) return OS32_ERR_NOSYS;
        *where = "mode_count";
        int count = api->gfx2_mode_count(a, 0, GFX2_FMT_PLANAR4);
        if (count < 0) return count;
        for (int h = 200; h <= HEIGHT; h += 200) {
            *where = "mode";
            *height = 0;
            int i;
            for (i = 0; i < count; i++) {
                GFX2_ModeInfo m;
                rc = api->gfx2_mode_get(a, 0, GFX2_FMT_PLANAR4, i, &m);
                if (rc) return rc;
                if (m.w != PC98_DISPLAY_WIDTH || m.h != h) continue;
                rc = gfx2_draw_mode(g, m.id);
                if (rc) return rc;
                *height = h;
                *last_height = h;
                rc = probe(api, g, h, step, where);
                if (rc) return rc;
                break;
            }
            if (i == count) return OS32_ERR_NOSYS;
        }
        return 0;
    }
    return OS32_ERR_NOSYS;
}

int gfxdiag_legacy(KernelAPI *api, int step, int seconds, const char **where, int *height)
{
    hold_seconds = seconds;
    *where = "enter";
    *height = 0;
    GX *g;
    int rc = gfx2_draw_enter(GFX2_ENTER_BUILTIN | 2, &g);
    if (rc) return rc;
    int last_height = 0;
    rc = modes(api, g, step, where, height, &last_height);
    int close_rc = gfx2_draw_close(g);
    if (close_rc) {
        *where = "close";
        *height = last_height;
    }
    return close_rc ? close_rc : rc;
}
