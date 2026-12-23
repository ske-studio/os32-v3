/* Public-API-only, fixed-step PC-98 GX scroll observation harness.
 * Row code at x=32..319 is binary y, MSB first; each bit is 32 pixels.
 * TVRAM labels do not present or alter the graphics buffer being observed.
 */
#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include "libos32gfx2.h"
#include <stdio.h>

static int seconds;

static GX *g;
static GXSurface *screen;
#define INDEX(c) ((GXColor){GX_COLOR_INDEX, (c)})

static KernelAPI *api;

static int pause_at(int height, int step, int lines, int offset,
                    const char *phase)
{
    char label[80];
    int x;
    snprintf(label, sizeof(label), "H=%d step=%d delta=%d sum=%d %s SPACE=next ESC=quit",
             height, step, lines, offset, phase);
    for (x = 0; x < 80; x++) {
        char ch = label[x];
        if (!ch) break;
        api->tvram_putchar_at(x, 0, ch, ATTR_WHITE);
    }
    for (; x < 80; x++) api->tvram_putchar_at(x, 0, ' ', ATTR_WHITE);
    for (;;) {
        int key = diag_wait_key(api, seconds);
        if (key < 0 || (key & 255) == 27) return 0;
        if ((key & 255) == ' ') return 1;
    }
}

static int draw_rows(int height)
{
    int y, bit;
    for (y = 0; y < height; y++) {
        if (gfx2_draw_fill(screen, (GXRect){0, y, 640, 1}, INDEX((u8)(1 + y % 15)))) return -1;
        for (bit = 0; bit < 9; bit++) {
            if (gfx2_draw_fill(screen, (GXRect){32 + bit * 32, y, 32, 1}, INDEX((y & (1 << (8 - bit))) ? 15 : 0))) return -1;
        }
        if (gfx2_draw_fill(screen, (GXRect){0, y, 8, 1}, INDEX((y & 1) ? 15 : 0))) return -1;
        if (gfx2_draw_fill(screen, (GXRect){632, y, 8, 1}, INDEX((y & 1) ? 0 : 15))) return -1;

    }
    for (y = 0; y + 16 <= height; y += 16) {
        char number[12];
        snprintf(number, sizeof(number), "row %03d", y);
        if (gfx2_draw_kcg_utf8(screen, 352, y, number, 1, INDEX(15), &INDEX(0)) < 0) return -1;
    }
    return 0;
}

static int present(int height)
{
    return height == 200 ? gfx2_draw_present_200(g, screen) : gfx2_draw_present(g, NULL);
}

static int observe(int height, GXSurface *wrap)
{
    int values[7] = {-1, 0, 1, height - 1, height, height + 1,
                     -3 * height - 1};
    int i, offset = 0;
    u32 gray[16];
    for (i = 0; i < 16; i++) gray[i] = 0x111111u * i;
    if (gfx2_draw_palette(g, 0, 16, gray)) return -1;
    if (draw_rows(height)) return -1;
    if (present(height)) return -1;
    if (!pause_at(height, 0, 0, 0, "INIT")) return 0;
    for (i = 0; i < 7; i++) {
        int p;
        int delta = (values[i] % height + height) % height;
        if (delta) {
            GXRect top = {0, 0, 640, delta};
            GXRect rest = {0, delta, 640, height - delta};
            if (gfx2_draw_copy(wrap, top, screen, top, NULL) ||
                gfx2_draw_copy(screen, (GXRect){0, 0, 640, rest.h}, screen, rest, NULL) ||
                gfx2_draw_copy(screen, (GXRect){0, rest.h, 640, delta}, wrap, top, NULL) ||
                present(height)) return -1;
        }
        offset = (offset + delta) % height;
        if (!pause_at(height, i + 1, values[i], offset, "CALL")) return 0;
        for (p = 1; p <= 2; p++) {
            /* A small changed marker forces a dirty present, hence a flip
             * on the planar backend. Keep the row code and edges intact. */
            if (gfx2_draw_fill(screen, (GXRect){560, 32, 48, 16}, INDEX((u8)(p == 1 ? 15 : 4)))) return -1;
            if (present(height)) return -1;
            if (!pause_at(height, i + 1, values[i], offset,
                          p == 1 ? "PRESENT1" : "PRESENT2")) return 0;
        }
    }
    return 1;
}

static int probe_mode(int height)
{
    GXSurface *wrap;
    int next = -1;
    if (height == 200) {
        if (gfx2_draw_enter_200(&g, &screen)) return -1;
    } else if (gfx2_draw_enter(0, &g)) return -1;
    GFX2_SessionInfo session;
    int a, n = api->gfx2_adapter_count();
    u32 sid;
    for (a = 0; a < n; a++)
        if (!api->gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &sid)) break;
    if (a >= n || api->gfx2_session_info(a, &session) ||
        session.transfer_fmt != GFX2_FMT_INDEX8) goto done;
    if (height != 200) {
        GFX2_HeadInfo head;
        if (api->gfx2_head_info(a, 0, &head) || head.w != 640 ||
            head.h != height || gfx2_draw_screen(g, &screen)) goto done;
    }
    if (!gfx2_draw_create(g, 640, height, GFX2_FMT_INDEX8, GX_USAGE_CPU, &wrap)) {
        next = observe(height, wrap);
        if (gfx2_draw_free(wrap)) next = -1;
    }
    if (height == 200 && gfx2_draw_free(screen)) next = -1;
done:
    return gfx2_draw_close(g) ? -1 : next;
}

int __cdecl main(int argc, char **argv, KernelAPI *kapi)
{
    seconds = diag_option(kapi, &argc, argv, DIAG_SECONDS, DIAG_NONE);
    if (seconds <= 0) return 1;
    api = kapi;
    api->kcg_init();
    int next = probe_mode(200);
    if (next > 0) next = probe_mode(400);
    api->tvram_clear();
    api->kprintf(ATTR_WHITE, "hwscroll_probe ended (guest comparison required).\r\n");
    return next < 0 ? 1 : 0;
}
