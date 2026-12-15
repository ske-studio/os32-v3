/* GFX2 D5. Hold P1..P7 for capture, then report after leaving graphics. */
#include "os32api.h"
#include "os32_gfx2_ext2d.h"
#include "os32_gfx2_video.h"
#include <stddef.h>

static KernelAPI *api;
static u32 ticks;
static struct {
    const char *name;
    int rc;
} steps[32];
static int count;
static const char *failure;
static int error;

static int record(const char *name, int rc, int expected)
{
    steps[count].name = name;
    steps[count++].rc = rc;
    if (rc == expected) return 0;
    if (!failure) {
        failure = name;
        error = rc ? rc : 1;
    }
    return 1;
}

static int args(int argc, char **argv)
{
    u32 seconds = 5;
    if (argc > 2) return 1;
    if (argc == 2) {
        const char *p = argv[1];
        seconds = 0;
        for (int i = 0; i < 4 && *p >= '0' && *p <= '9'; ++i, ++p)
            seconds = seconds * 10 + (*p - '0');
        if (*p || !seconds) return 1;
    }
    ticks = seconds * OS32_TICK_HZ;
    return 0;
}

static void hold(void)
{
    u32 start = api->get_tick();
    while ((u32)(api->get_tick() - start) < ticks) {
        if (api->kbd_trygetchar() == 'n') break;
        api->sys_halt();
    }
}

static void exercise(GX *g)
{
    GFX2_AdapterInfo info;
    GFX2_SessionInfo session;
    GFX2_HeadInfo head;
    GXSurface *draw, *cursor;
    int a, n = api->gfx2_adapter_count();
    for (a = 0; a < n; ++a)
        if (!api->gfx2_adapter_info(a, &info) && (info.flags & GFX2_AF_ACTIVE)) break;
    if (record("adapter", n < 0 ? n : a == n, 0) ||
        record("session", api->gfx2_session_info(a, &session), 0) ||
        record("head", api->gfx2_head_info(a, 0, &head), 0) ||
        record("screen", gfx2_draw_screen(g, &draw), 0)) return;

    GXRect full = {0, 0, head.w, head.h}, part = {190, 110, 150, 120};
    if (record("fill", gfx2_draw_fill(draw, full, (GXColor){GX_COLOR_INDEX, 1}), 0) ||
        record("P1", gfx2_draw_present(g, NULL), 0)) return;
    hold();

    static u8 cross[16][16][4];
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            int dx = x < 8 ? 7-x : x-8, dy = y < 8 ? 7-y : y-8;
            int d = dx < dy ? dx : dy;
            /* Premultiplied white, independent of CPU byte order. */
            for (int c = 0; c < 4; ++c)
                cross[y][x][c] = d == 0 ? 255 : d == 1 ? 128 : 0;
        }
    GXRect shape = {0, 0, 16, 16};
    if (record("cursor", gfx2_draw_create(g, 16, 16, GFX2_FMT_ARGB8888, GX_USAGE_CPU, &cursor), 0))
        return;
    if (!record("put", gfx2_draw_put(cursor, shape, cross, sizeof(cross[0])), 0))
        record("image", gfx2_draw_cursor_image(g, 0, cursor), 0);
    record("free-cursor", gfx2_draw_free(cursor), 0);
    if (failure || record("move", gfx2_draw_cursor_move(g, 0, 100, 100), 0) ||
        record("P2", gfx2_draw_cursor_show(g, 0, 1), 0)) return;
    hold();

    static u8 stripes[48][32][4];
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 32; ++x) {
            u8 *p = stripes[y][x];
            p[0] = p[2] = (x & 4) ? 180 : 48;
            p[1] = p[3] = 128;
        }
    GFX2_VideoAllocation video;
    if (record("video", gfx2_video_create(a, session.adapter_gen, GFX2_VIDEO_FMT_YUY2,
                                           64, 48, &video), 0)) return;
    GFX2_VideoUpload upload = {
        .f=video.frame, .in={{(u32)stripes, 0, sizeof(stripes[0]), sizeof(stripes)}}
    };
    GFX2_VideoOverlaySet set = {
        .h={GFX2_EXT_OVERLAY_SET, sizeof(set)}, .check=1, .f=video.frame,
        .src={0, 0, 64, 48}, .target={200, 120, 128, 96}, .filter=GFX2_VIDEO_FILTER_NEAREST
    };
    GFX2_VideoOverlayOff off = {.h={GFX2_EXT_OVERLAY_OFF, sizeof(off)}};
    if (record("upload", gfx2_video_upload(g, &upload), 0) ||
        record("SET check", gfx2_draw_extended(g, NULL, NULL, NULL, &set.h), GFX2_HOW_SW))
        goto release;
    set.check = 0;
    if (record("P3", gfx2_draw_extended(g, NULL, NULL, NULL, &set.h), 0)) goto release;
    hold();
    if (record("fill-part", gfx2_draw_fill(draw, part, (GXColor){GX_COLOR_INDEX, 2}), 0) ||
        record("P4", gfx2_draw_present(g, &part), 0)) goto disable;
    hold();
    u8 inside, outside;
    if (record("get-in", gfx2_draw_get(draw, (GXRect){195,115,1,1}, &inside, 1), 0) ||
        record("get-out", gfx2_draw_get(draw, (GXRect){10,10,1,1}, &outside, 1), 0) ||
        record("colors", inside != 2 || outside != 1, 0) ||
        record("P5", gfx2_draw_cursor_move(g, 0, 260, 160), 0)) goto disable;
    hold();
    if (record("P6", gfx2_draw_cursor_show(g, 0, 0), 0)) goto disable;
    hold();
disable:
    record("P7", gfx2_draw_extended(g, NULL, NULL, NULL, &off.h), 0);
    if (!failure) hold();
release:
    record("free-video", gfx2_video_free(a, session.adapter_gen, &video), 0);
}

int main(int argc, char **argv, KernelAPI *kernel)
{
    GX *g;
    api = kernel;
    if (!record("args", args(argc, argv), 0) &&
        !record("enter", gfx2_draw_enter(0, &g), 0)) {
        exercise(g);
        record("close", gfx2_draw_close(g), 0);
    }
    for (int i = 0; i < count; ++i)
        api->kprintf(7, "gxlayer %s rc=%d\n", steps[i].name, steps[i].rc);
    if (failure) api->kprintf(7, "gxlayer FAIL stage=%s rc=%d\n", failure, error);
    else api->kprintf(7, "gxlayer PASS rc=0 points=7\n");
    return !!failure;
}
