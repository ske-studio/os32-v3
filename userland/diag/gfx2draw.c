/* Hold each stable picture for the requested time, or press 'n' to advance. */
#include "os32api.h"

enum { MAX_MODES = 4, COLORS = 16, SAMPLES = 6 };
enum { HOLD_SECONDS = 5, HOLD_DIGITS = 4 };
static u32 hold_ticks;
static KernelAPI *api;
static u32 adapter, gen, fmt, home, draw;
static int count, points, switches;
static GFX2_ModeInfo modes[MAX_MODES];
static GFX2_SurfaceDesc screen;
static const char *stage;
static struct {
    u32 mode, w, h, sid;
    int rc;
    char show;
} point[4 * MAX_MODES + 1];
static struct {
    int after_point;
    u32 sid;
    int desc, check, put;
} stale[MAX_MODES];

static int exercise(void);
static int read_hold(int argc, char **argv);
static void report(int rc);

/* Keep the entry point before the helpers, as in the other guest diagnostics. */
int main(int argc, char **argv, KernelAPI *kernel)
{
    api = kernel;
    api->tvram_clear();
    stage = "args";
    if (read_hold(argc, argv)) {
        report(1);
        return 1;
    }
    stage = "enter";
    int rc = api->gfx2_display_enter(0, &adapter, &gen);
    if (rc == 0) {
        rc = exercise();
        int leave = api->gfx2_display_leave(adapter);
        if (rc == 0) {
            stage = "leave";
            rc = leave;
        }
    }
    report(rc < 0 ? rc : !!rc);
    return !!rc;
}

static int read_hold(int argc, char **argv)
{
    u32 seconds = HOLD_SECONDS;
    if (argc > 2) return 1;
    if (argc == 2) {
        const char *p = argv[1];
        seconds = 0;
        for (int n = 0; n < HOLD_DIGITS && *p >= '0' && *p <= '9'; ++n, ++p)
            seconds = seconds * 10 + (u32)(*p - '0');
        if (*p || !seconds) return 1;
    }
    hold_ticks = seconds * OS32_TICK_HZ;
    return 0;
}

static void report(int rc)
{
    api->kprintf(7, "gfx2draw a=%u gen=%u fmt=%u modes=%d home=%u\n",
                 adapter, gen, fmt, count, home);
    int s = 0;
    for (int i = 0; i < points; ++i) {
        api->kprintf(7, "gfx2draw P%d mode=%u %ux%u sid=%x rc=%d show=%c\n",
                     i + 1, point[i].mode, point[i].w, point[i].h,
                     point[i].sid, point[i].rc, point[i].show);
        if (s < switches && stale[s].after_point == i + 1) {
            api->kprintf(7, "gfx2draw stale sid=%x desc=%d check=%d put=%d\n",
                         stale[s].sid, stale[s].desc, stale[s].check, stale[s].put);
            ++s;
        }
    }
    if (rc) api->kprintf(7, "gfx2draw stage=%s rc=%d\n", stage, rc);
    api->kprintf(7, "gfx2draw %s rc=%d points=%d\n", rc ? "FAIL" : "PASS", !!rc, points);
}

static void capture(u32 mode, char show, int rc)
{
    point[points].mode = mode;
    point[points].w = screen.w;
    point[points].h = screen.h;
    point[points].sid = draw;
    point[points].rc = rc;
    point[points].show = show;
    ++points;
    u32 start = api->get_tick();
    while ((u32)(api->get_tick() - start) < hold_ticks) {
        if (api->kbd_trygetchar() == 'n') break;
        api->sys_halt();
    }
}

static int submit(GFX2_Op *ops, u32 n, int *submitted)
{
    u32 done = 0, fence = 0;
    *submitted = api->gfx2_submit(adapter, ops, n, gen, &done, &fence);
    if (*submitted < 0) return *submitted;
    if (done != n) return 1;
    return fence ? api->gfx2_fence_wait(adapter, fence, 1000) : 0;
}

static u8 numbers[COLORS];
static GFX2_Op row_put(int y)
{
    return (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=draw, .dy=y, .dw=COLORS, .dh=1,
                     .pitch=COLORS, .data=(u32)numbers};
}

static int row_points(u32 mode)
{
    static u8 readback[COLORS];
    int y = screen.h - 1, put, submitted;
    for (int i = 0; i < COLORS; ++i) {
        numbers[i] = i;
        readback[i] = 0xff;
    }
    GFX2_Op op = row_put(y);
    stage = "put";
    int rc = submit(&op, 1, &put);
    if (rc) return rc;
    op = (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw, .sy=y, .sw=COLORS, .sh=1,
                   .pitch=COLORS, .data=(u32)readback};
    stage = "get";
    rc = submit(&op, 1, &submitted);
    if (rc) return rc;
    for (int i = 0; i < COLORS; ++i)
        if (readback[i] != i) return 1;
    capture(mode, 'Z', put);
    stage = "part";
    rc = api->gfx2_present_draw(adapter, 0, 7, y, 2, 1);
    if (rc < 0) return rc;
    capture(mode, 'N', rc);
    return 0;
}

static int picture(u32 mode, char show)
{
    static const u8 pattern[SAMPLES] = {5, 1, 2, 4, 7, 3};
    static GFX2_Op ops[SAMPLES];
    static u8 pixels[SAMPLES];
    int w = screen.w, h = screen.h, submitted;
    const int x[SAMPLES] = {0, 0, w-16, 0, w-16, w/2-8};
    const int y[SAMPLES] = {0, 0, 0, h-8, h-8, h/2-4};
    for (int i = 0; i < SAMPLES; ++i)
        ops[i] = (GFX2_Op){.op=GFX2_OP_FILL, .rop=GFX2_ROP_PATCOPY, .dst=draw,
            .dx=x[i], .dy=y[i], .dw=i ? 16 : w, .dh=i ? 8 : h,
            .fg={.v=show == 'A' ? pattern[i] : 15-pattern[i]}};
    stage = "fill";
    int rc = submit(ops, SAMPLES, &submitted);
    if (rc) return rc;
    for (int i = 0; i < SAMPLES; ++i) {
        pixels[i] = 0xff;
        ops[i] = (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw,
            .sx=i ? x[i]+8 : w/4, .sy=i ? y[i]+4 : h/4, .sw=1, .sh=1,
            .pitch=1, .data=(u32)&pixels[i]};
    }
    stage = "pixel";
    rc = submit(ops, SAMPLES, &submitted);
    if (rc) return rc;
    for (int i = 0; i < SAMPLES; ++i)
        if (pixels[i] != (show == 'A' ? pattern[i] : 15-pattern[i])) return 1;
    stage = "flip";
    rc = api->gfx2_present_draw(adapter, 0, 0, 0, w, h);
    if (rc < 0) return rc;
    capture(mode, show, rc);
    return 0;
}

static int four_points(u32 mode)
{
    int rc = row_points(mode);
    if (rc) return rc;
    rc = picture(mode, 'A');
    return rc ? rc : picture(mode, 'B');
}

static int get_screen(const GFX2_ModeInfo *mode)
{
    int rc = api->gfx2_screen_surface(adapter, 0, GFX2_ROLE_DRAW, &draw);
    if (rc) return rc;
    rc = api->gfx2_surface_desc(draw, &screen);
    if (rc) return rc;
    return screen.w != mode->w || screen.h != mode->h;
}

static int switch_mode(const GFX2_ModeInfo *mode)
{
    GFX2_HeadInfo head;
    stage = "head";
    int rc = api->gfx2_head_info(adapter, 0, &head);
    if (rc) return rc;
    stage = "mode-set";
    rc = api->gfx2_mode_set(adapter, 0, head.connector_mask, mode->id, head.scanout_sid);
    if (rc) return rc;

    stage = "stale";
    int s = switches++;
    GFX2_Op op = row_put(0);
    u32 how, done, fence;
    GFX2_SurfaceDesc old;
    stale[s].after_point = points;
    stale[s].sid = draw;
    stale[s].desc = api->gfx2_surface_desc(draw, &old);
    stale[s].check = api->gfx2_check_actual(adapter, gen, &op, &how);
    stale[s].put = api->gfx2_submit(adapter, &op, 1, gen, &done, &fence);
    if (stale[s].desc != OS32_ERR_STALE) return stale[s].desc < 0 ? stale[s].desc : 1;
    if (stale[s].check != OS32_ERR_STALE) return stale[s].check < 0 ? stale[s].check : 1;
    if (stale[s].put != OS32_ERR_STALE) return stale[s].put < 0 ? stale[s].put : 1;
    stage = "new-screen";
    rc = get_screen(mode);
    if (rc) return rc;
    if (draw == stale[s].sid) return 1;
    rc = api->gfx2_head_info(adapter, 0, &head);
    if (rc) return rc;
    return head.mode_id != mode->id;
}

static int enumerate(int *home_index)
{
    stage = "modes";
    int n = api->gfx2_mode_count(adapter, 0, fmt);
    if (n < 0) return n;
    count = n;
    if (n < 1 || n > MAX_MODES) return 1;
    int matches = 0;
    for (int i = 0; i < n; ++i) {
        int rc = api->gfx2_mode_get(adapter, 0, fmt, i, &modes[i]);
        if (rc) return rc;
        if (modes[i].id == home) {
            *home_index = i;
            ++matches;
        }
    }
    GFX2_ModeInfo sentinel = modes[n-1];
    int rc = api->gfx2_mode_get(adapter, 0, fmt, n, &sentinel);
    if (rc != OS32_ERR_INVAL) return rc < 0 ? rc : 1;
    for (unsigned i = 0; i < sizeof(sentinel); ++i)
        if (((u8 *)&sentinel)[i] != ((u8 *)&modes[n-1])[i]) return 1;
    return matches != 1;
}

static int verify_palette(void)
{
    /* RGB888 values from the observation table, including the grey set before Z. */
    static const u32 expected[COLORS] = {
        0x000000, 0x000077, 0x770000, 0x770077, 0x007700, 0x007777, 0x777700, 0x777777,
        0x555555, 0x0000ff, 0xff0000, 0xff00ff, 0x00ff00, 0x00ffff, 0xffff00, 0xffffff
    };
    static u32 rgb[COLORS];
    stage = "palette-get";
    int rc = api->gfx2_palette_get(adapter, 0, 0, 0);
    if (rc != COLORS) return rc < 0 ? rc : 1;
    rc = api->gfx2_palette_get(adapter, 0, COLORS, rgb);
    if (rc) return rc;
    for (int i = 0; i < COLORS; ++i)
        if (rgb[i] != expected[i]) return 1;
    return 0;
}

static int exercise(void)
{
    GFX2_SessionInfo session;
    GFX2_HeadInfo head;
    int home_index = 0;
    stage = "session";
    int rc = api->gfx2_session_info(adapter, &session);
    if (rc) return rc;
    fmt = session.display_fmt;
    if (session.adapter_gen != gen || session.transfer_fmt != GFX2_FMT_INDEX8 ||
        session.colors != COLORS) return 1;
    stage = "head";
    rc = api->gfx2_head_info(adapter, 0, &head);
    if (rc) return rc;
    home = head.mode_id;
    if (!home || !head.scanout_sid) return 1;
    rc = enumerate(&home_index);
    if (rc) return rc;
    stage = "screen";
    rc = get_screen(&modes[home_index]);
    if (rc) return rc;
    stage = "palette";
    static const u32 grey = 0x555555;
    rc = api->gfx2_palette(adapter, 8, 1, &grey);
    if (rc) return rc;
    rc = four_points(home);
    if (rc) return rc;
    for (int i = 0; i < count; ++i) {
        if (i == home_index) continue;
        rc = switch_mode(&modes[i]);
        if (rc) return rc;
        rc = four_points(modes[i].id);
        if (rc) return rc;
    }
    if (count > 1) {
        rc = switch_mode(&modes[home_index]);
        if (rc) return rc;
        rc = picture(home, 'A');
        if (rc) return rc;
    }
    return verify_palette();
}
