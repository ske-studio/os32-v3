/* GFX_OVERLAY_DIAG §4. Included by gfxdiag.c. */
#include "os32_gfx2_ext2d.h"

struct overlay_diag {
    GX *g;
    GXSurface *screen, *cursor;
    u32 a, ag, key;
    int w, h, count, m[2];
    GFX2_VideoAllocation frame[5];
    char lines[4][72];
};

static void overlay_pixel(int x, int y, int k, u8 yuv[3])
{
    static const u8 color[][3] = {
        {81,90,240}, {145,54,34}, {41,240,110}, {235,128,128},
        {210,16,146}, {170,166,16}, {16,128,128}
    };
    int bar = 8 + k * 8 % 136, line = x * 120 / 160;
    int c = x / 54;
    if (x < 4 || y < 4) c = 3;
    else if (y >= 116) c = 4;
    else if (x >= 156) c = 5;
    else if (x >= bar && x < bar + 8) c = 6;
    else if (y == line || y == line + 1) c = 3;
    memcpy(yuv, color[c], 3);
}

static int overlay_fill(const GFX2_VideoFrame *f, int k)
{
    for (int p = 0; p < 3 && f->p[p].sid; p++) {
        void *va;
        u32 pitch, sid = f->p[p].sid;
        int rc = api->gfx2_lock(sid, 0, &va, &pitch);
        if (rc) return rc;
        for (int y = 0; y < 120; y += p ? 2 : 1) {
            u8 *row = (u8 *)va + (p ? y / 2 : y) * pitch;
            for (int x = 0; x < 160; x += 2) {
                u8 c[3], odd[3];
                overlay_pixel(x, y, k, c);
                if (!p) {
                    overlay_pixel(x + 1, y, k, odd);
                    *row++ = c[0];
                    if (f->fmt == GFX2_VIDEO_FMT_YUY2) *row++ = c[1];
                    *row++ = odd[0];
                    if (f->fmt == GFX2_VIDEO_FMT_YUY2) *row++ = c[2];
                } else if (f->fmt == GFX2_VIDEO_FMT_NV12) {
                    *row++ = c[1];
                    *row++ = c[2];
                } else *row++ = c[f->fmt == GFX2_VIDEO_FMT_YV12 ? 3 - p : p];
            }
        }
        rc = api->gfx2_unlock(sid);
        if (rc) return rc;
    }
    return 0;
}

static int overlay_set(struct overlay_diag *d, int frame, GXRect target,
                       u32 filter, u32 key_mode, u32 check)
{
    GFX2_VideoOverlaySet set = {
        .h = {.code = GFX2_EXT_OVERLAY_SET, .bytes = sizeof(set)}, .check = check,
        .f = d->frame[frame].frame, .src = {0,0,160,120}, .target = target,
        .filter = filter, .key_mode = key_mode, .key = key_mode ? d->key : 0
    };
    return gfx2_draw_extended(d->g, NULL, NULL, NULL, &set.h);
}

static int overlay_bands(struct overlay_diag *d, GXRect r)
{
    for (int y = r.y; y < r.y + r.h; ) {
        int end = (y / 16 + 1) * 16;
        if (end > r.y + r.h) end = r.y + r.h;
        GXColor c = {GX_COLOR_ARGB, y & 16 ? 0xff777777 : 0xff000077};
        int rc = gfx2_draw_fill(d->screen, (GXRect){r.x,y,r.w,end-y}, c);
        if (rc) return rc;
        y = end;
    }
    return gfx2_draw_present(d->g, &r);
}

static int overlay_caption(struct overlay_diag *d, const char *text)
{
    GXRect r = {168,0,d->w-168,8};
    int rc = gfx2_draw_fill(d->screen, r, (GXColor){GX_COLOR_ARGB, 0xff000000});
    for (int i = 0; !rc && text[i]; i++)
        rc = gfx2_draw_putchar(d->screen, r.x + i*8, 0, text[i], (GXColor){GX_COLOR_ARGB, 0xffffffff});
    return rc ? rc : gfx2_draw_present(d->g, &r);
}

static const char *const overlay_names[] = {"yuy2","yv12","i420","nv12","edge-tl","edge-br","key"};

static int overlay_route(struct overlay_diag *d, int frame, GXRect target, const char **route)
{
    stage = "check";
    int how = overlay_set(d, frame, target, GFX2_VIDEO_FILTER_NEAREST, 0, 1);
    if (how != GFX2_HOW_SW && how != GFX2_HOW_HW) return how ? how : 1;
    *route = "cpu";
    if (how == GFX2_HOW_HW) {
        GFX2_ExtCaps c;
        stage = "caps";
        u32 code = GFX2_VIDEO_CAP(4, d->frame[frame].frame.fmt, GFX2_VIDEO_FILTER_NEAREST);
        int rc = api->gfx2_ext_caps(d->a, d->ag, code, &c);
        if (rc) return rc;
        *route = c.hw ? "layer" : "blit";
    }
    return 0;
}

static int overlay_route_line(struct overlay_diag *d, int frame, const char *driver, GXRect target)
{
    const char *route;
    int rc = overlay_route(d, frame, target, &route);
    if (rc) return rc;
    snprintf(d->lines[frame], sizeof(d->lines[frame]), "gfxdiag overlay driver=%s fmt=%s route=%s\n",
             driver, overlay_names[frame], route);
    return 0;
}

static int overlay_motion(struct overlay_diag *d, GXRect target)
{
    GX *g = d->g;
    int x = target.x - 32, y = target.y - 32;
    stage = "cursor";
    int rc = gfx2_draw_create(g, 32, 32, GFX2_FMT_ARGB8888, GX_USAGE_CPU, &d->cursor);
    if (!rc) rc = gfx2_draw_fill(d->cursor, (GXRect){0,0,32,32}, (GXColor){GX_COLOR_ARGB, 0xff000000});
    if (!rc) rc = gfx2_draw_fill(d->cursor, (GXRect){2,2,28,28}, (GXColor){GX_COLOR_ARGB, 0xffffffff});
    if (!rc) rc = gfx2_draw_cursor_image(g, 0, d->cursor);
    if (!rc) rc = gfx2_draw_cursor_move(g, 0, x, y);
    if (!rc) rc = gfx2_draw_cursor_show(g, 0, 1);
    if (rc) return rc;

    u32 start = api->get_tick(), last = start;
    int n = 0, next = 1;
    for (int k = 1; !n || k <= 2*n; k++) {
        stage = "fill";
        int frame = d->m[next];
        rc = overlay_fill(&d->frame[frame].frame, k);
        if (rc) return rc;
        while (api->get_tick() - last < (OS32_TICK_HZ + 29) / 30) api->sys_yield();
        last = api->get_tick();
        stage = "motion";
        rc = overlay_set(d, frame, target, GFX2_VIDEO_FILTER_NEAREST, 0, 0);
        if (rc) return rc;
        next ^= 1;
        if (n) {
            int i = k - n - 1;
            stage = "cursor";
            rc = gfx2_draw_cursor_move(g, 0, x + (target.w+32)*i/(n-1), y + (target.h+32)*i/(n-1));
            if (rc) return rc;
        } else if (k >= 5 && api->get_tick() - start >= 2 * OS32_TICK_HZ) n = k;
    }
    stage = "cursor";
    return gfx2_draw_cursor_show(g, 0, 0);
}

static int overlay_off(struct overlay_diag *d)
{
    GFX2_VideoOverlayOff off = {.h = {.code = GFX2_EXT_OVERLAY_OFF, .bytes = sizeof(off)}};
    return gfx2_draw_extended(d->g, NULL, NULL, NULL, &off.h);
}

static void overlay_log(const char *name, const char *when, const char *route, int rc)
{
    char line[80];
    snprintf(line, sizeof(line), "%s %s route=%s rc=%d\r\n", name, when, route, rc);
    api->serial_puts(line);
}

static int overlay_steps(struct overlay_diag *d, GXRect center)
{
    static const struct {
        const char *name;
        int frame, delay;
    } steps[] = {
        {"1 yv12", 1, 3}, {"1 off", -1, 0}, {"2 yuy2", 0, 4},
        {"3 off", -1, 3}, {"4 yuy2", 0, 4}, {"5 yv12", 1, 3}
    };
    const char *route = "cpu";
    for (unsigned i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        int frame = steps[i].frame;
        int rc = frame < 0 ? 0 : overlay_route(d, frame, center, &route);
        stage = steps[i].name;
        overlay_log(stage, "begin", rc ? "?" : route, rc);
        if (rc) {
            overlay_log(stage, "end", "?", rc);
            return rc;
        }
        rc = frame < 0 ? overlay_off(d) :
             overlay_set(d, frame, center, GFX2_VIDEO_FILTER_NEAREST, 0, 0);
        overlay_log(stage, "end", route, rc);
        if (rc) return rc;
        u32 start = api->get_tick();
        while (api->get_tick() - start < (u32)steps[i].delay * OS32_TICK_HZ)
            api->sys_yield();
    }
    return 0;
}

static int overlay_run(GX *g, u32 a, u32 ag, int w, int h, const char *driver,
                       u32 colors, struct overlay_diag *d)
{
    static const u32 formats[] = {GFX2_VIDEO_FMT_YUY2, GFX2_VIDEO_FMT_YV12,
                                  GFX2_VIDEO_FMT_I420, GFX2_VIDEO_FMT_NV12};
    *d = (struct overlay_diag){.g=g, .a=a, .ag=ag, .w=w, .h=h, .m={2,4}};
    stage = "screen";
    int rc = gfx2_draw_screen(g, &d->screen);
    if (!rc && colors) rc = video_palette(g);
    int accelerated = 0;
    for (int i = 0; !rc && i < (overlay_diag_mode ? 2 : 5); i++) {
        u32 fmt = formats[i == 4 ? d->m[0] : i];
        GFX2_ExtCaps c;
        stage = "caps";
        rc = api->gfx2_ext_caps(a, ag, GFX2_VIDEO_CAP(4, fmt, GFX2_VIDEO_FILTER_NEAREST), &c);
        if (rc) break;
        if (!i && c.now_hw) d->m[0] = 0;
        if (i >= 2 && i < 4 && !accelerated && c.now_hw) {
            d->m[0] = i;
            accelerated = 1;
        }
        stage = "create";
        rc = gfx2_video_create(a, ag, fmt, 160, 120, c.now_hw ? GFX2_POOL_VRAM : GFX2_POOL_SYSMEM,
                               &d->frame[i]);
        if (rc && c.now_hw)
            rc = gfx2_video_create(a, ag, fmt, 160, 120, GFX2_POOL_SYSMEM, &d->frame[i]);
        if (rc) break;
        d->count++;
        stage = "fill";
        rc = overlay_fill(&d->frame[i].frame, 0);
    }

    GXRect center = {(w-160)/2,(h-120)/2,160,120}, box = {(w-320)/2,(h-240)/2,320,240};
    u32 smooth = d->m[0] ? GFX2_VIDEO_FILTER_BILINEAR : GFX2_VIDEO_FILTER_NEAREST;
    const struct {
        int frame;
        GXRect target;
        u32 filter, key;
        const char *caption;
    } scenes[] = {
        {0, center, GFX2_VIDEO_FILTER_NEAREST, 0, "1 yuy2 RGB, white top/left, yellow bottom, cyan right"},
        {1, center, GFX2_VIDEO_FILTER_NEAREST, 0, "2 yv12 same RGB and white diagonal"},
        {2, center, GFX2_VIDEO_FILTER_NEAREST, 0, "3 i420 same RGB and white diagonal"},
        {3, center, GFX2_VIDEO_FILTER_NEAREST, 0, "4 nv12 same RGB and white diagonal"},
        {d->m[0], {-160,-120,320,240}, smooth, 0, "5 edge-tl green/blue, no wrap"},
        {d->m[0], {w-160,h-120,320,240}, smooth, 0, "6 edge-br red/green, black bar"},
        {d->m[0], box, smooth, 1, "7 key black KEY stripe, no purple"}
    };
    if (!rc) {
        stage = "draw";
        rc = overlay_bands(d, (GXRect){0,0,w,h});
    }
    if (overlay_diag_mode) {
        if (!rc) rc = overlay_steps(d, center);
        goto cleanup;
    }
    for (int i = 0; !rc && i < 7; i++) {
        stage = "draw";
        rc = overlay_caption(d, scenes[i].caption);
        if (!rc && i < 4) rc = overlay_route_line(d, i, driver, center);
        if (!rc && scenes[i].key) {
            u8 pixel[4] = {0};
            rc = gfx2_draw_fill(d->screen, box, (GXColor){GX_COLOR_ARGB, 0xffff00ff});
            if (!rc) rc = gfx2_draw_present(g, &box);
            if (!rc) rc = gfx2_draw_get(d->screen, (GXRect){box.x,box.y,1,1}, pixel, 4);
            for (int j = 0; j < 4; j++) d->key |= (u32)pixel[j] << (8*j);
        }
        if (rc) break;
        stage = overlay_names[i];
        rc = overlay_set(d, scenes[i].frame, scenes[i].target, scenes[i].filter, scenes[i].key, 0);
        if (!rc && scenes[i].key) {
            stage = "draw";
            GXRect band = {box.x+152,box.y,16,240};
            rc = gfx2_draw_fill(d->screen, band, (GXColor){GX_COLOR_ARGB, 0xff000000});
            for (int j = 0; !rc && j < 3; j++)
                rc = gfx2_draw_putchar(d->screen, band.x+4, band.y+108+j*8, "KEY"[j],
                                       (GXColor){GX_COLOR_ARGB, 0xffffffff});
            if (!rc) rc = gfx2_draw_present(g, &band);
        }
        if (!rc) diag_wait_key(api, seconds);
    }
    if (!rc) {
        stage = "draw";
        rc = overlay_bands(d, box);
        if (!rc) rc = overlay_caption(d, "8 motion bar moves right, cursor crosses without trails");
        if (!rc) rc = overlay_motion(d, center);
    }
cleanup:
    if (!rc) stage = "off";
    if (overlay_diag_mode) overlay_log("cleanup off", "begin", "cpu", rc);
    int release = overlay_off(d);
    if (overlay_diag_mode) overlay_log("cleanup off", "end", "cpu", release);
    if (!rc) rc = release;
    if (!rc && !overlay_diag_mode) {
        stage = "draw";
        rc = overlay_caption(d, "9 off stripes only");
        if (!rc) diag_wait_key(api, seconds);
    }
    if (!rc) stage = "cursor";
    release = gfx2_draw_cursor_show(g, 0, 0);
    if (!rc) rc = release;
    if (!rc) stage = "free";
    if (d->cursor) {
        release = gfx2_draw_free(d->cursor);
        if (!rc) rc = release;
    }
    while (d->count) {
        release = gfx2_video_free(a, ag, &d->frame[--d->count]);
        if (!rc) rc = release;
    }
    return rc;
}
