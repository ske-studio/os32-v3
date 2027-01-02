#include "os32api.h"
#include "sys/include/gfx_measure_wire.h"
#include <stdarg.h>

/* Exercise the guest HAL command against the same slots a guest receives. */
#define main hal_test_main
#include "userland/diag/hal_test.c"
#undef main

static int status[2], reads, screen, init_calls, shutdown_calls;
static int fills, blits, reports, done, failure;
static int count(void) { return 1; }
static int adapter(u32 a, GFX2_AdapterInfo *o)
{
    o->flags = GFX2_AF_ACTIVE;
    o->driver[0] = 0;
    return 0;
}
static int session(u32 a, GFX2_SessionInfo *o)
{
    *o = (GFX2_SessionInfo){.transfer_fmt=GFX2_FMT_INDEX8};
    return 0;
}
static int surface(u32 a, u32 head, u32 role, u32 *sid)
{
    *sid = 1;
    return role != GFX2_ROLE_DRAW;
}
static int describe(u32 sid, GFX2_SurfaceDesc *o)
{
    *o = (GFX2_SurfaceDesc){.pool=GFX2_POOL_VRAM, .w=640, .h=480};
    return 0;
}
static int plan(u32 a, u32 gen, const GFX2_Op *op, u32 *how)
{
    *how = GFX2_HOW_HW;
    return op->dst != 1 || (op->op != GFX2_OP_FILL && op->op != GFX2_OP_COPY);
}
int gfx2_draw_enter(u32 mode, GX **g) { init_calls++; *g = (GX *)&screen; return 0; }
int gfx2_draw_screen(GX *g, GXSurface **s) { *s = (GXSurface *)g; return 0; }
int gfx2_draw_close(GX *g) { shutdown_calls++; return 0; }
/* The screen is already 8 bit, so no mode change is needed. */
int gfx2_draw_screen_info(GX *g, int *w, int *h, unsigned long *colors)
{
    *w = 640;
    *h = 480;
    *colors = 256;
    return 0;
}
int gfx2_draw_mode_pick(GX *g, const GFX2_ModeWant *want, GFX2_ModeInfo *out) { return OS32_ERR_NOTFOUND; }
int gfx2_draw_mode(GX *g, unsigned long id) { return OS32_ERR_INVAL; }
/* HAL draws the same pattern on every row. */
static u8 row[96];
int gfx2_draw_fill(GXSurface *s, GXRect r, GXColor color)
{
    fills++;
    for (int x = 0; x < r.w; x++) row[r.x + x] = color.value;
    return 0;
}
int gfx2_draw_copy(GXSurface *d, GXRect dr, GXSurface *s, GXRect sr, const GXColor *key)
{
    blits++;
    for (int x = sr.w - 1; x >= 0; x--) row[dr.x + x] = row[sr.x + x];
    return 0;
}
int gfx2_draw_flush(GX *g) { return 0; }
int gfx2_draw_present(GX *g, const GXRect *r) { return 0; }
int gfx2_draw_get(GXSurface *s, GXRect r, void *out, u32 pitch)
{
    for (int y = 0; y < r.h; y++)
        for (int x = 0; x < r.w; x++) ((u8 *)out)[y * pitch + x] = row[r.x + x];
    return 0;
}
static int stats(void *out)
{
    int i = reads++;
    if (i > 1) return OS32_ERR_IO;
    if (!status[i])
        *(GFX_Stats *)out = (GFX_Stats){ .present_bytes = 16 * i, .commits = i, .hw_ops = 2 * i };
    return status[i];
}
static i32 debug(u32 op, void *out, u32 size)
{
    if (op != 0x47585354U || size != sizeof(GFX_Stats)) return OS32_ERR_INVAL;
    return stats(out);
}
static void print(u8 attr, const char *fmt, ...)
{
    if (fmt[0] == 'h' && fmt[1] == 'w' && fmt[2] == '_' && fmt[3] == 'o') {
        va_list args;
        va_start(args, fmt);
        unsigned before = va_arg(args, unsigned), after = va_arg(args, unsigned);
        unsigned present = va_arg(args, unsigned), commits = va_arg(args, unsigned);
        va_end(args);
        reports++;
        if (before != 0 || after != 2 || present != 16 || commits != 1) failure = 1;
    }
    if (attr == 0xc1) done++;
}
static KernelAPI api = {
    .version = KAPI_VERSION, .kprintf = print,
    .gfx2_adapter_count = count, .gfx2_adapter_info = adapter, .gfx2_session_info = session,
    .gfx2_screen_surface = surface, .gfx2_surface_desc = describe, .gfx2_check_actual = plan,
    .kdebug_call = debug
};
static int check(void)
{
    for (int mask = 0; mask < 4; mask++) {
        status[0] = mask & 1 ? OS32_ERR_NOSYS : 0;
        status[1] = mask & 2 ? OS32_ERR_NOSYS : 0;
        reads = reports = init_calls = shutdown_calls = fills = blits = done = failure = 0;
        if (hal_test_main(0, 0, &api)) return 1;
        if (init_calls != 1 || shutdown_calls != 1 ||
            fills != 2 || blits != 2 || done != 1) return 1;
#ifdef KDEBUG_MEASURE
        if (reads != 2) return 1;
        if (reports != (mask == 0) || failure) return 2;
#else
        if (reads || reports) return 2;
#endif
    }
    return 0;
}
void _start(void)
{
    int rc = check();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
