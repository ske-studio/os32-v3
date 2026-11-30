#include "userland/ppc/display_probe_stats.h"
#include <stdarg.h>

/* Exercise the guest HAL command against the same slots a guest receives. */
#define main hal_test_main
#include "userland/diag/hal_test.c"
#undef main

static int status[2], reads, running, queries, init_calls, shutdown_calls;
static int fills, blits, reports, done, failure;
static unsigned bytes;
static void screen(void *out)
{
    *(GFX_ScreenInfo *)out = (GFX_ScreenInfo){
        .flags = GFX_CAP_HW_FILL | GFX_CAP_HW_BLT, .format = GFX_FMT_PACKED8
    };
}
static void init(void) { init_calls++; }
static void shutdown(void) { shutdown_calls++; }
static int fill(int x, int y, int w, int h, u8 color) { fills++; return 0; }
static int blit(int dx, int dy, int sx, int sy, int w, int h) { blits++; return 0; }
static int stats(void *out)
{
    int i = reads++;
    if (i > 1) return OS32_ERR_IO;
    if (!status[i])
        *(GFX_Stats *)out = (GFX_Stats){ .present_bytes = bytes * i, .commits = i, .hw_ops = 2 * i };
    return status[i];
}
static i32 mem_stat(i32 owner, void *out, u32 size)
{
    queries++;
    ((MemStat *)out)->kdebug_state = running;
    return sizeof(MemStat);
}
static void print(u8 attr, const char *fmt, ...)
{
    if (fmt[0] == 'h' && fmt[1] == 'w' && fmt[2] == '_' && fmt[3] == 'o') {
        va_list args;
        va_start(args, fmt);
        unsigned before = va_arg(args, unsigned), after = va_arg(args, unsigned);
        va_end(args);
        reports++;
        if (before != 0 || after != 2) failure = 1;
    }
    if (attr == 0xc1) done++;
}
static KernelAPI api = {
    .version = KAPI_VERSION, .gfx_screen_info = screen, .kprintf = print,
    .gfx_init = init, .gfx_shutdown = shutdown, .gfx_stats = stats,
    .gfx_hw_fill_rect = fill, .gfx_hw_blit = blit, .mem_stat = mem_stat
};
static int check(void)
{
    for (int mask = 0; mask < 4; mask++) {
        status[0] = mask & 1 ? OS32_ERR_NOSYS : 0;
        status[1] = mask & 2 ? OS32_ERR_NOSYS : 0;
        reads = reports = init_calls = shutdown_calls = fills = blits = done = failure = 0;
        hal_test_main(0, 0, &api);
        if (init_calls != 1 || shutdown_calls != 1 ||
            fills != 1 || blits != 1 || done != 1) return 1;
#ifdef KDEBUG_MEASURE
        if (reads != 2) return 1;
        if (reports != (mask == 0) || failure) return 2;
        for (running = 0; running < 2; running++) {
            DisplayProbeStats pair;
            bytes = 16;
            reads = queries = 0;
            probe_stats_begin(&api, &pair);
            int expected = mask == 0 || mask == 3;
            if (running && mask) expected = 0;
            if (probe_stats_match(&api, &pair, 16, 1) != expected || reads != 2) return 3;
        }
#else
        if (reads || reports || queries) return 2;
#endif
    }
#ifdef KDEBUG_MEASURE
    status[0] = status[1] = 0;
    DisplayProbeStats pair;
    reads = 0;
    probe_stats_begin(&api, &pair);
    if (probe_stats_match(&api, &pair, 0, 1)) return 3;
#endif
    return 0;
}
void _start(void)
{
    int rc = check();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
