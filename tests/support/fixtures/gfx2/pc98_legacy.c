#define GFX2_PC98_LEASE
#define GFX2_PC98_DEFINE_BASE
#include "gfx2_pc98_base.inc"
#include "shell_service.h"
#include "surface_query.h"
#include "pc98_display_abi.h"
#include "userland/lib/gfx/v2/gx_internal.h"

int gfxdiag_legacy(KernelAPI *api, int step, int seconds, const char **where, int *height);
static unsigned captures, rasters, first_page;
static u8 arena[512*1024] __attribute__((aligned(16)));
static unsigned used;
void *calloc(unsigned n, unsigned bytes)
{
    unsigned start = used;
    used += (n * bytes + 15) & ~15u;
    if (used > sizeof(arena)) pc98_host_exit(12);
    return arena + start;
}
void free(void *ptr) {}

static int identity(u32 *app, u32 *ledger, u32 *gen)
{
    struct caller_access c;
    caller_access_get_user(&c);
    *app = c.app_id;
    *ledger = c.owner;
    *gen = c.generation;
    return 0;
}

#ifndef LEGACY_STEP
#define LEGACY_STEP 0
#endif
enum { STOPS = LEGACY_STEP ? 9 : 6 };

static void discard_char(char ch, u8 attr) {}

static u32 now;
static u32 diag_tick(void) { return now; }
static int cursor_x(void) { return 0; }
static i32 advance(void) { now += 100; return 0; }
static void notice(u8 attr, const char *fmt, ...) {}

static int capture(void)
{
#ifdef LEGACY_TIMEOUT
    if (captures == 2) return -1;
#endif
    unsigned step = captures % STOPS;
    unsigned h = captures < STOPS ? 200 : 400;
    /* Step adds raster (same as flip2), end and full. */
    int flipped = step == 1 || step == 2 || step == 4 || (LEGACY_STEP && (step == 5 || step == 8));
    int wrapped = step >= 2 && step <= (LEGACY_STEP ? 5 : 4);
    if (!step) first_page = dp;
    if (gfx_current_height != h || dp != (first_page ^ flipped) ||
        vram_scroll_y != (wrapped ? h - 1 : 0)) pc98_host_exit(13);
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < 640; x++) {
            unsigned color = !y ? 2 : y == h-1 ? 4 : 7;
            if (x >= 80 && x < 96) color = 15;
            if (!x && !y && (step == 1 || wrapped)) color ^= 1;
            if (step >= (LEGACY_STEP ? 7 : 5) && x >= 560 && x < 576 && y >= 32 && y < 48) color = 15;
            for (unsigned p = 0; p < 4; p++)
                if (!!(banks[dp][p][80*y+x/8] & (128 >> (x%8))) != !!(color & (1u << p)))
                    pc98_host_exit(14);
        }
    ++captures;
    return 0;
}

static int enter_builtin(u32 mode, u32 *a, u32 *gen)
{
    if (mode != (GFX2_ENTER_BUILTIN | 2)) pc98_host_exit(1);
    return gfx2_display_enter(mode, a, gen);
}

static int no_config(const char *key, char *out, u32 cap) { return 0; }

static KernelAPI api = {
    .bootcfg_get=no_config, .shell_putchar=discard_char, .sys_yield=advance, .kprintf=notice, .console_get_cursor_x=cursor_x,
    .caller_identity=identity, .get_tick=diag_tick, .kbd_trygetkey=capture, .pc98_display=pc98_display,
    .gfx2_caps=gfx2_caps, .gfx2_palette_get=gfx2_palette_get,
    .gfx2_adapter_count=gfx2_adapter_count, .gfx2_adapter_info=gfx2_adapter_info,
    .gfx2_adapter_gen=gfx2_adapter_gen, .gfx2_display_enter=enter_builtin,
    .gfx2_display_leave=gfx2_display_leave, .gfx2_screen_surface=gfx2_screen_surface,
    .gfx2_surface_desc=gfx2_surface_desc, .gfx2_session_info=gfx2_session_info,
    .gfx2_head_info=gfx2_head_info, .gfx2_mode_count=gfx2_mode_count,
    .gfx2_mode_get=gfx2_mode_get, .gfx2_mode_set=gfx2_mode_set,
    .gfx2_submit=gfx2_submit, .gfx2_fence_wait=gfx2_fence_wait,
    .gfx2_present_draw=gfx2_present_draw, .gfx2_flip=gfx2_flip, .gfx2_check_actual=gfx2_check_actual
};
KernelAPI *kapi = &api;

int geforce_pc98_safe(void) { return 1; }
int pc98_raster_play(const PC98Row *rows, u32 count, const u32 *rgb)
{
    if (CHILD_MODE) return OS32_ERR_IO;
    if (count != 2 || rows[0].line || rows[1].line != (rasters ? 399 : 398) || captures != 5 + STOPS*rasters ||
        rows[0].index != 15 || rows[0].r != 15 || rows[0].g || rows[0].b ||
        rows[1].index != 15 || rows[1].g != 15 || rows[1].r || rows[1].b)
        pc98_host_exit(15);
    ++rasters;
    return 0;
}

/* A6 changes the bank behind an already acquired VRAM pointer. */
static u8 aperture[4][GVRAM_PLANE_SIZE];
static int mapped;

u8 *__wrap_display_planar_plane(unsigned plane)
{
    if (!mapped) {
        kmemcpy(aperture, banks[wp], sizeof(aperture));
        mapped = 1;
    }
    return aperture[plane];
}

void __wrap_pc98_host_out(unsigned port, unsigned value)
{
    if (mapped && port == GDC_ACCESS_PAGE) {
        kmemcpy(banks[wp], aperture, sizeof(aperture));
        kmemcpy(aperture, banks[value], sizeof(aperture));
    }
    pc98_host_out(port, value);
}

static u8 pixels[128000];

static void origin(unsigned page, unsigned y, unsigned h)
{
    unsigned sad = y * 40, sl = y * (400 / h);
    u8 params[] = {sad, sad >> 8, (400-sl) << 4, (400-sl) >> 4, 0, 0, sl << 4, sl >> 4};
    if (output_count < 11 || dp != page || wp != (page ^ 1)) pc98_host_exit(7);
    unsigned start = output_count - 11;
    if (outputs[start].port != GDC_GFX_CMD || outputs[start].value != GDC_CMD_SCROLL ||
        outputs[start+1].port != GDC_DISP_PAGE || outputs[start+10].port != GDC_ACCESS_PAGE)
        pc98_host_exit(7);
    for (unsigned i = 0; i < 8; i++)
        if (outputs[start+2+i].port != GDC_GFX_PARAM || outputs[start+2+i].value != params[i])
            pc98_host_exit(7);
}

static void exercise(u32 draw, u32 h, unsigned page)
{
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    ctx->saved[0][0] = 0x55;
    pc98_select_origin(0, h, page);
    PC98Begin b = {(u32)pixels, 320*h, 640, h};
    unsigned before = output_count;
    if (pc98_display(PC98_BEGIN, draw, (u32)&b, sizeof(b) - 1) != OS32_ERR_INVAL ||
        output_count != before) pc98_host_exit(4);
    if (pc98_display(PC98_BEGIN, draw, (u32)&b, sizeof(b)) || pixels[0] != 0x55 ||
        banks[0][0][0] != 0x55 || banks[1][0][0] != 0x55) pc98_host_exit(2);
    origin(page, 0, h);
    PC98Rect r[] = {{0,0,1,1}, {640,0,1,1}};
    PC98Present p = {(u32)pixels, 320*h, (u32)r, 2, 0, 0};
    pixels[0] = 0xff;
    before = output_count;
    if (pc98_display(PC98_PRESENT, draw, (u32)&p, 24) != OS32_ERR_INVAL ||
        output_count != before || banks[wp][0][0] != 0x55) pc98_host_exit(4);
    p.count = 1;
    if (pc98_display(PC98_PRESENT, draw, (u32)&p, 24) ||
        banks[dp][0][0] != 0xd5 || banks[wp][0][0] != 0x55) pc98_host_exit(5);
    origin(page ^ 1, 0, h);
    u32 y = h - 1;
    if (pc98_display(PC98_SCROLL, draw, (u32)&y, 4)) pc98_host_exit(7);
    origin(page ^ 1, y, h);
    pixels[0] = 0;
    p.previous = (u32)r;
    p.prev_count = 1;
    p.rects = (u32)&r[1];
    r[1].x = 639;
    pixels[79] = 1;
    if (pc98_display(PC98_PRESENT, draw, (u32)&p, 24) ||
        banks[dp][0][0] != 0xd5 || banks[dp][0][79] != 1) pc98_host_exit(6);
    origin(page, y, h);
    p.previous = p.rects;
    p.count = 0;
    if (pc98_display(PC98_PRESENT, draw, (u32)&p, 24) ||
        banks[dp][0][79] != 1) pc98_host_exit(6);
    origin(page ^ 1, y, h);
    before = output_count;
    p.prev_count = 0;
    if (pc98_display(PC98_PRESENT, draw, (u32)&p, 24) || output_count != before)
        pc98_host_exit(6);
    PC98Row row = {399, 1, 15, 0, 0};
    PC98Raster raster = {(u32)&row, 1};
    if (pc98_display(PC98_RASTER, draw, (u32)&raster, 8) != OS32_ERR_IO ||
        output_count != before) pc98_host_exit(6);
    if (pc98_display(PC98_END, draw, 0, 0) || dp != page || wp == page || vram_scroll_y ||
        banks[0][0][0] != 0x55 || banks[1][0][0] != 0x55 ||
        banks[0][0][79] || banks[1][0][79]) pc98_host_exit(8);
}

/* Model the PowerMac GX session around the unsupported planar operation. */
#if CHILD_MODE == 3
static GX of_session;
int gfx2_draw_enter(u32 mode, GX **out)
{
    if (mode != (GFX2_ENTER_BUILTIN | 2)) pc98_host_exit(16);
    *out = &of_session;
    return 0;
}
int gfx2_draw_close(GX *g) { return g == &of_session ? 0 : OS32_ERR_IO; }
#endif
static int calls;
static int unsupported(u32 op, u32 sid, u32 addr, u32 bytes)
{
    PC98Begin *b = (PC98Begin *)addr;
    if (op != 1 || sid || bytes != 16 || b->width != 640 || b->height != 400 ||
        b->size != 128000) pc98_host_exit(16);
    u8 *out = (u8 *)b->pixels;
    for (unsigned i = 0; i < b->size; i++)
        if (out[i] != 0xa5) pc98_host_exit(16);
    if (++calls == 2) out[b->size-1] ^= 1;
    return calls == 3 ? 0 : OS32_ERR_NOSYS;
}

void _start(void)
{
    const char *where;
    int height;
    if (CHILD_MODE == 3) {
        static KernelAPI stub = {.pc98_display=unsupported};
        if (gfxdiag_legacy(&stub, 0, 60, &where, &height) != OS32_ERR_NOSYS ||
            gfxdiag_legacy(&stub, 0, 60, &where, &height) != 1 ||
            gfxdiag_legacy(&stub, 0, 60, &where, &height) != 1 || calls != 3) pc98_host_exit(16);
        pc98_host_exit(0);
    }
    u32 a, gen, draw;
    pc98_base_init();
    gui = 1;
    appslot_gui_registration(1);
    if (gfx_enter_for(owner, GFX2_ENTER_BUILTIN | 3, &a, &gen) != OS32_ERR_INVAL ||
        gfx_enter_for(owner, 4, &a, &gen) != OS32_ERR_INVAL) pc98_host_exit(1);
    if (gfx_enter_for(owner, 1, &a, &gen)) pc98_host_exit(1);
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(1);
    u32 done, fence;
    GFX2_Op fill = {.op=GFX2_OP_FILL, .dst=draw, .dw=1, .dh=1,
                    .fg.v=5, .rop=GFX2_ROP_PATCOPY};
    if (gfx2_submit(a, &fill, 1, gen, &done, &fence) ||
        gfx2_present_draw(a, 0, 0, 0, 1, 1)) pc98_host_exit(1);
    int mode = CHILD_MODE;
    AppSlot *child = appslot_at(APP_ID_MIN);
    child->state = APP_STATE_RUNNING;
    child->cpl3 = child->gui = 1;
    child->parent = APP_ID_SHELL;
    child->hdr_flags = OS32X_FLAG_GFX;
    child->exec_gen = 5;
    if (appslot_gfx_arm(1)) pc98_host_exit(1);
    appslot_gfx_commit(APP_ID_MIN);
    appslot_switch_to(APP_ID_MIN);
    if (!mode) {
        int rc = gfxdiag_legacy(kapi, LEGACY_STEP, 60, &where, &height);
#ifdef LEGACY_TIMEOUT
        if (!rc || captures != 2 || now != 6000) pc98_host_exit(17);
#else
        if (rc) pc98_host_exit(50-rc);
        if (captures != 2*STOPS || rasters != 2) pc98_host_exit(15);
#endif
    } else {
        if (gfx_enter_for(APP_ID_MIN, GFX2_ENTER_BUILTIN | mode, &a, &gen) ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(1);
        if (gfx2_present_draw(a, 0, 0, 0, 640, 400 / mode)) pc98_host_exit(11);
        for (unsigned page = 0; page < 2; page++)
            exercise(draw, 400 / mode, page);
        if (gfx_leave_for(APP_ID_MIN, a)) pc98_host_exit(9);
    }
    if (gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) != 1)
        pc98_host_exit(9);
    appslot_gfx_owner_exit(APP_ID_MIN);
    appslot_switch_to(APP_ID_SHELL);
    GFX2_Op background = {.op=GFX2_OP_FILL, .dw=640, .dh=400, .rop=GFX2_ROP_PATCOPY};
    if (vram_scroll_y || !gfx2_active()->head[0].binding.alias ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &fill.dst)) pc98_host_exit(9);
    background.dst = fill.dst;
    if (gfx2_submit(a, &background, 1, gfx2_active()->gen, &done, &fence) ||
        gfx2_submit(a, &fill, 1, gfx2_active()->gen, &done, &fence) ||
        gfx2_present_draw(a, 0, 0, 0, 640, 400)) pc98_host_exit(9);
    /* A neighbor update preserves the WM's first repaint. */
    fill.dx = 1;
    fill.fg.v = 2;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &fill.dst) ||
        gfx2_submit(a, &fill, 1, gfx2_active()->gen, &done, &fence) || done != 1 ||
        gfx2_present_draw(a, 0, 1, 0, 1, 1) ||
        banks[dp][0][0] != 0x80 || banks[dp][1][0] != 0x40 ||
        banks[dp][2][0] != 0x80 || banks[dp][3][0]) pc98_host_exit(9);
    pc98_host_exit(0);
}
