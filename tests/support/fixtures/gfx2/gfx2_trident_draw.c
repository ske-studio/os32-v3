#include "overlay_row.h"
#include "layer_private.h"
#include "extended.h"
#include "os32_gfx2_ext2d.h"
#define GFX2_PC98_DEFINE_BASE
#include "gfx2_pc98_base.inc"
#include "trident_device_fake.h"
#include "sys/dev/video/trident/trident_module.h"
#include "sys/dev/video/trident/resources.c"
#include "sys/hal/gfx/sync/sync_int.h"

#include "bwce/model.h"

static unsigned provisional_index8;
static int track_configure(const struct tri_mode *mode, u32 bytes, bool final)
{
    int rc = configure(mode, bytes, final);
    if (!rc && !final && mode->bpp == 8) ++provisional_index8;
    return rc;
}

static struct trident_fake chip;
struct bwce_model bridge;

int __real_ledger_surface_regen(u32 sid, const struct ledger_surface *geom);
int __wrap_ledger_surface_regen(u32 sid, const struct ledger_surface *geom)
{
    if (!ledger_surfaces[sid].npages) pc98_host_exit(32);
    return __real_ledger_surface_regen(sid, geom);
}
#ifdef MODE_LAYERS
static int trident_power(unsigned step)
{
    return (chip.gr[0x23] & 3) == (step ? 0 : 3) &&
           (chip.ext_dac[4] & 3) == (step ? 3 : 0);
}
#endif
u8 trident_aperture[TRI_BAR0_DECODE_BYTES] __attribute__((aligned(PAGE_SIZE)));
GfxBackend gfx_backend_trident;
volatile u32 tick_count, kctx_irq_depth, kctx_exc_depth;
static const struct TridentDiagnosticOps *diag;

static int read_status(void *ctx, enum trident_space space, u32 off, u8 *out)
{
    static u8 status;
    if (space == TRI_SPACE_REGS && (off == TRI_CR_COLOR + 6 || off == TRI_CR_MONO + 6)) {
        status ^= 8;
        *out = status;
        return 0;
    }
    return trident_fake_io.read8(ctx, space, off, out);
}

static unsigned ge_commands, transfers, dac_data_writes;
int __real_gfxsync_write_rows(GfxSyncCtx *, u32, u32, u32, u32, const u8 *, u32);
int __wrap_gfxsync_write_rows(GfxSyncCtx *ctx, u32 x, u32 y, u32 w, u32 h, const u8 *src, u32 pitch)
{
#ifdef BWCE_TEST
    if (!bridge.first_transfer) bridge.first_transfer = ++bridge.tick;
#endif
    ++transfers;
    return __real_gfxsync_write_rows(ctx, x, y, w, h, src, pitch);
}

static int track_port(void *ctx, u16 port, u8 value)
{
#ifdef BWCE_TEST
    if (port == 0xfac && value == 2) {
        bridge.route_on = ++bridge.tick;
        damage_text(0xffff);
    }
    if (port == 0x68 && value == 15) {
        bridge.route_off = ++bridge.tick;
        damage_text(0);
    }
#endif
    if (port == PC98_ROUTE_PORT) route_value = value;
    return trident_fake_io.port8(ctx, port, value);
}

int pc98_route_safe(void) { return !(route_value & PC98_ROUTE_MASK); }

static int count_command(void *ctx, enum trident_space space, u32 off, u8 value)
{
    if (space == TRI_SPACE_REGS && off == TRI_DAC_DATA) ++dac_data_writes;
    if (space == TRI_SPACE_REGS && off == 0x2124) ++ge_commands; /* GE_COMMAND */
    return trident_fake_io.write8(ctx, space, off, value);
}
int __wrap_trident_regs_bind(struct trident_device *d)
{
    static struct trident_io io;
    io = trident_fake_io;
    io.read8 = read_status;
    io.write8 = count_command;
    io.port8 = track_port;
    d->io = &io;
    d->io_opaque = &chip;
#ifdef BWCE_TEST
    d->route_probe = record_probe;
#endif
    return 0;
}

static int arm(int (*restore)(void *), void *ctx, u32 who) { return 0; }
int serial_gate_active(void) { return 0; }
void serial_puts_polled(const char *s) {}
void serial_puts(const char *s) {}
u32 cpu_loops_per_tick(void) { return 0; }
int sys_time_now(u32 *lo, u32 *hi) { *lo = *hi = 0; return 0; }
int lease_revoke_surface(u32 sid) { return 0; }
/* Exercise the real ledger's create, regen and release. Only its page/PCI
 * ownership inputs come from the host allocator and the modeled BAR. */
static u32 limit_pfn = PHYSMEM_MAX_PFN;
struct ledger_region ledger_regions[LEDGER_MAX_REGIONS];
u32 ledger_region_count;
static u32 ram_owner = LEDGER_OWNER_BOOT;
static int owner_ram(u32 who) { return who == ram_owner || who == LEDGER_OWNER_GSHELL; }
static int owner_ok(u32 who) { return who == resources.owner || owner_ram(who) || who == LEDGER_OWNER_BOOT; }
static int page_owned(u32 p, u32 who)
{
    return (who == ram_owner || who == LEDGER_OWNER_BOOT) && p >= (u32)pages / PAGE_SIZE &&
           p - (u32)pages / PAGE_SIZE < next_page;
}
int ledger_transfer(u32 p, int n, u32 from, u32 to)
{
    if (from != ram_owner || !owner_ram(to)) return 0;
    ram_owner = to;
    return 1;
}
int ledger_resource_page_mapped(u32 rid, u32 p)
{
    return rid == 0 && p >= TRI_BAR0_PHYS / PAGE_SIZE &&
           p - TRI_BAR0_PHYS / PAGE_SIZE < sizeof(trident_aperture) / PAGE_SIZE;
}
#include "sys/kern/mm/pgalloc_surface.inc"

int gfxsync_cfg_lookup(const char *key, struct gfxsync_cfg *out)
{
    if (!TRI_DIRECT) return OS32_ERR_NOTFOUND;
    *out = (struct gfxsync_cfg){.mode=GFXSYNC_DIRECT, .read=GFXSYNC_R_DIRECT, .unit=1};
    return 0;
}

static int fail_unmap, fail_stop, fail_reset;
int paging_gfx2_map(struct addrspace *as, u32 va, u32 pa, u32 n, u32 flags) { return 0; }
int __wrap_paging_lease_unmap(struct addrspace *as, u32 va, u32 n) { return fail_unmap; }
int __real_tri_video_stop(struct trident_device *, bool);
int __wrap_tri_video_stop(struct trident_device *d, bool release)
{
    return fail_stop ? TRI_E_ACCESS : __real_tri_video_stop(d, release);
}
static u32 last_mode_id;
static unsigned mode_calls, applies, full_updates;
int __real_gfx2_palette_update(struct gfx2_adapter *, u32, u32, const u32 *);
int __wrap_gfx2_palette_update(struct gfx2_adapter *a, u32 first, u32 count, const u32 *colors)
{
    if (!first && count == 256) ++full_updates;
    return __real_gfx2_palette_update(a, first, count, colors);
}

int __real_gfx2_mode_apply(struct gfx2_adapter *, u32, u32, const GFX2_ModeInfo *, struct gfx2_surf *);
int __wrap_gfx2_mode_apply(struct gfx2_adapter *a, u32 h, u32 mask,
                           const GFX2_ModeInfo *mode, struct gfx2_surf *s)
{
    ++applies;
    return __real_gfx2_mode_apply(a, h, mask, mode, s);
}

int __real_tri_mode_set(struct trident_device *, const struct tri_mode *);
int __wrap_tri_mode_set(struct trident_device *d, const struct tri_mode *m)
{
    ++mode_calls;
    last_mode_id = m->id;
    return fail_reset ? TRI_E_BUSY : __real_tri_mode_set(d, m);
}

static void check_lock(u32 a, u32 display, u32 sid, u32 target)
{
    void *va;
    u32 pitch, restored;
    unsigned modes = mode_calls;
    if (gfx2_lock(sid, GFX2_LOCK_DISCARD, &va, &pitch) ||
        gfx2_mode_set(a, 0, 1, target, display) != OS32_ERR_BUSY || mode_calls != modes) pc98_host_exit(11);
    fail_unmap = 1;
    if (gfx2_unlock(sid) != OS32_ERR_IO ||
        gfx2_mode_set(a, 0, 1, target, display) !=
            (sid == display ? OS32_ERR_STALE : OS32_ERR_IO) || mode_calls != modes) pc98_host_exit(12);
    if (sid == display && gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &restored) != OS32_ERR_INVAL)
        pc98_host_exit(12);
    fail_unmap = 0;
    /* Reset the retained mapping before the next fixture case. */
    if (gfx2_lock_revoke(&gfx2_surfs[sid % GFX2_MAX_SURFACES])) pc98_host_exit(12);
}

static const u8 pixel_pattern[2][12] = {{1,2,3,4,5,6,7,8}, {10,11,12,13,14,15,16,17}};

static void pixels(u32 a, u32 gen, u32 draw)
{
    const struct tri_surface *v = &resources.display;
    int y = v->height - 2;
    u8 *front = trident_aperture + v->off + y * v->pitch;
    for (int j = 0; j < 2; ++j) kmemset(front + j * v->pitch, 0x97, v->pitch);
    GFX2_Op op = {.op=GFX2_OP_HOSTDATA, .dst=draw, .dy=y, .dw=2, .dh=2,
                  .pitch=sizeof(pixel_pattern[0]), .data=(u32)pixel_pattern};
    u32 done, fence;
    unsigned commands = ge_commands;
    for (int x = 3; x <= 9; x += 6) {
        op.dx = x;
        if (gfx2_submit(a, &op, 1, gen, &done, &fence) || done != 1) pc98_host_exit(5);
    }
    for (int j = 0; j < 2; ++j)
        for (u32 i = 0; i < v->pitch; ++i)
            if (front[j*v->pitch+i] != 0x97) pc98_host_exit(5);
    struct layer_head *layers = gfx2_active()->head[0].binding.layers;
    layers->current[1] = (struct layer_candidate){.visible=1, .how=GFX2_HOW_SW,
        .x=3, .y=y, .w=1, .h=1, .box={3,y,1,1}, .cursor={.pfn=V2P(pages)/PAGE_SIZE+next_page}};
    if (next_page >= sizeof(pages)/PAGE_SIZE) pc98_host_exit(3);
    kmemset(pages + next_page*PAGE_SIZE, 0, 4);
    if (gfx2_present_draw(a, 0, 3, y, 2, 2)) pc98_host_exit(5);
    layers->current[1] = (struct layer_candidate){0};
    if (!white_overlay(layers,3,y,front+3*v->cpp)) pc98_host_exit(5);
    for (int j = 0; j < 2; ++j)
        for (u32 i = 0; i < v->pitch; ++i) {
            u8 expected = i >= 3u*v->cpp && i < 5u*v->cpp ? pixel_pattern[j][i-3u*v->cpp] : 0x97;
            if (front[j*v->pitch+i] != expected) pc98_host_exit(5);
        }
    if (ge_commands != commands) pc98_host_exit(5);
    u8 read[2][12] = {{0}};
    op = (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw, .sx=9, .sy=y, .sw=2, .sh=2,
                   .pitch=sizeof(read[0]), .data=(u32)read};
    if (gfx2_submit(a, &op, 1, gen, &done, &fence) || gfx2_present_draw(a, 0, 9, y, 2, 2))
        pc98_host_exit(5);
    for (int j = 0; j < 2; ++j)
        if (memcmp(read[j], pixel_pattern[j], 2*v->cpp) ||
            memcmp(front+j*v->pitch+9*v->cpp, pixel_pattern[j], 2*v->cpp)) pc98_host_exit(5);
}

static void submit(u32 a, u32 gen, GFX2_Op op)
{
    u32 done, fence;
    if (gfx2_submit(a, &op, 1, gen, &done, &fence) || done != 1 || fence) pc98_host_exit(17);
}

/* Deny one byte in the last row while keeping the underlying buffer intact. */
static u32 denied_read, denied_write;
int __real_ring3_user_range_ok(u32 p, u32 n);
int __real_ring3_user_range_writable(u32 p, u32 n);
int __wrap_ring3_user_range_ok(u32 p, u32 n)
{
    return !(denied_read && denied_read - p < n) && __real_ring3_user_range_ok(p, n);
}
int __wrap_ring3_user_range_writable(u32 p, u32 n)
{
    return !(denied_write && denied_write - p < n) && __real_ring3_user_range_writable(p, n);
}

static void packed_rows(u32 a, u32 gen, u32 draw)
{
    unsigned cpp = resources.display.cpp, w = 7, h = 3, pitch = w * cpp + 1;
    u8 *pixels = user_ok + 256, *out = user_ok + 512;
    GFX2_Op *cmd = (GFX2_Op *)user_ok;
    u32 *done = (u32 *)(user_ok + 128), *fence = done + 1;
    u8 expected[96], input[96];
    u32 key = cpp == 4 ? 0xab001245 : 0x1245;
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=w, .dh=h,
                   .pitch=pitch, .data=(u32)pixels};
    GFX2_Op get = {.op=GFX2_OP_READBACK, .src=draw, .sw=w, .sh=h,
                   .pitch=pitch, .data=(u32)out};
    kmemset(pixels, 0xa5, h * pitch);
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x) {
            u32 value = x == 2 || x == 4 ? key : key + (cpp == 4 ? 0x10000 : 0x100) * (1 + x + y);
            kmemcpy(pixels + y*pitch + x*cpp, &value, cpp);
        }
    kmemcpy(input, pixels, h*pitch);
    for (unsigned step = 0; step < 3; ++step) {
        unsigned left = 0, top = 0;
        if (step == 0) {
            put.dx = get.sx = resources.display.width - 5;
            put.dy = get.sy = resources.display.height - 2;
            get.sw = 5; get.sh = 2;
        } else {
            put.dx = put.dy = 0;
            put.flags = step == 1 ? GFX2_F_CLIP : GFX2_F_SRCKEY;
            put.cx = put.cy = step == 1;
            put.cw = step == 1 ? w-1 : 0;
            put.ch = step == 1 ? h-1 : 0;
            if (step == 2) put.skey.v = put.skey.x = key;
            get.sx = get.sy = 0;
            get.sw = w; get.sh = h;
            left = put.cx; top = put.cy;
        }
        /* Save the untouched pixels in the clipped/keyed area. */
        kmemset(out, 0xc3, h*pitch);
        submit(a, gen, get);
        kmemcpy(expected, out, h*pitch);
        for (unsigned y = top; y < get.sh; ++y)
            for (unsigned x = left; x < get.sw; ++x)
                if (step != 2 || (x != 2 && x != 4))
                    kmemcpy(expected + y*pitch + x*cpp, pixels + y*pitch + x*cpp, cpp);
        submit(a, gen, put);
        kmemset(out, 0xc3, h*pitch);
        submit(a, gen, get);
        for (unsigned y = 0; y < h; ++y)
            for (unsigned i = y < get.sh ? get.sw*cpp : 0; i < pitch; ++i)
                if (out[y*pitch+i] != 0xc3) pc98_host_exit(24);
        if (memcmp(out, expected, h*pitch) || memcmp(pixels, input, h*pitch))
            pc98_host_exit(24);
        /* Give skipped key pixels a distinguishable background for the next case. */
        if (step == 1) {
            u8 blank[96] = {0};
            GFX2_Op clear = put;
            clear.flags = clear.cx = clear.cy = clear.cw = clear.ch = 0;
            clear.data = (u32)blank;
            submit(a, gen, clear);
        }
    }
    for (unsigned readback = 0; readback < 2; ++readback) {
        *cmd = readback ? get : put;
        if (readback) denied_write = get.data + h*pitch - 2;
        else {
            pixels[0] ^= 1;
            denied_read = put.data + h*pitch - 2;
        }
        kmemset(out, 0xc3, h*pitch);
        ring3_in_syscall = 1;
        u32 how = ~0u;
        if (gfx2_check_actual(a, gen, cmd, &how) != OS32_ERR_INVAL || how != ~0u ||
            gfx2_submit(a, cmd, 1, gen, done, fence) != OS32_ERR_INVAL || *done || *fence)
            pc98_host_exit(25);
        ring3_in_syscall = 0;
        denied_read = denied_write = 0;
        for (unsigned i = 0; i < h*pitch; ++i)
            if (out[i] != 0xc3) pc98_host_exit(25);
        submit(a, gen, get);
        if (memcmp(out, expected, h*pitch)) pc98_host_exit(25);
    }
}

static void window_copy(u32 a, u32 gen, u32 fmt)
{
    const struct tri_surface *v = &resources.display;
    const u8 data[2][20] = {
        {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16},
        {20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35},
    };
    u32 sid;
    GFX2_SurfaceDesc desc;
    if (gfx2_surface_create(a, 7, 2, fmt, GFX2_POOL_SYSMEM, GFX2_USE_RENDER2D, &sid) ||
        gfx2_surface_desc(sid, &desc) || desc.pitch == 3*v->cpp ||
        desc.pitch == v->pitch) pc98_host_exit(18);
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=sid, .dw=4, .dh=2,
                             .pitch=sizeof(data[0]), .data=(u32)data});
    if (gfx2_bind_window(1, a, gen, sid, desc.gen, 7, 2) ||
        gfx2_copy_window(1, (GXRect){1,0,3,2}, 19, 6) ||
        gfx2_present_draw(a, 0, 19, 6, 3, 2) || gfx2_unbind_window(1))
        pc98_host_exit(18);
    for (int j = 0; j < 2; ++j)
        if (memcmp(trident_aperture+v->off+(6+j)*v->pitch+19*v->cpp,
                   &data[j][v->cpp], 3*v->cpp)) pc98_host_exit(18);
    if (gfx2_surface_free(sid)) pc98_host_exit(18);
}

static void sparse_copy(u32 a, u32 gen, u32 draw)
{
    const u8 data[3][4] = {{7,9,7,9}, {9,7,7,9}, {7,7,7,7}};
    u8 bits[] = {0xa0, 0x50};
    enum { x0 = 32, y0 = 7, w = 16, h = 8, raw_color = 0xa7 };
    u32 sid;
    GFX2_SurfaceDesc desc;
    if (gfx2_surface_create(a, 7, 3, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &sid) || gfx2_surface_desc(sid, &desc) ||
        desc.pitch == sizeof(data[0])) pc98_host_exit(17);
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=sid, .dw=4, .dh=3,
                             .pitch=sizeof(data[0]), .data=(u32)data});
    for (int keyed = 0; keyed <= 1; ++keyed) {
        u8 initial[h][w], written[h][w] = {{0}}, result[h][w];
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) initial[y][x] = 100 + y*w + x;
        if (keyed) initial[2][6] = 9;
        submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=draw, .dx=x0, .dy=y0,
                                 .dw=w, .dh=h, .pitch=w, .data=(u32)initial});
        if (gfx2_present_draw(a, 0, x0, y0, w, h)) pc98_host_exit(17);

        int dx = keyed ? 5 : 2, dy = keyed ? 2 : 1;
        GFX2_Op op = {.op=GFX2_OP_MONO, .dst=draw, .dx=x0+dx, .dy=y0+dy, .dw=8, .dh=2,
            .fg={200,0}, .bg={0,GFX2_CX_TRANSPARENT}, .pitch=1, .data=(u32)bits};
        if (keyed) op = (GFX2_Op){.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY,
            .flags=GFX2_F_SRCKEY, .src=sid, .dst=draw, .dx=x0+dx, .dy=y0+dy, .dw=4, .dh=3,
            .sw=4, .sh=3, .skey={7,7}};
        submit(a, gen, op);
        for (int y = 0; y < op.dh; ++y)
            for (int x = 0; x < op.dw; ++x)
                if (keyed ? data[y][x] != 7 : bits[y] & (0x80 >> x))
                    written[dy+y][dx+x] = keyed ? 9 : 200;

        const struct tri_surface *v = &resources.display;
        u8 *front = trident_aperture + v->off + y0*v->pitch + x0;
        if (keyed && front[2*v->pitch+6] != 9) pc98_host_exit(17);
        for (int y = 0; y < h; ++y)
            kmemset(resources.client+(y0+y)*resources.client_surface.pitch+x0, raw_color, w);
        gfx_backend_trident.present_rect(x0, y0, w, h);
        if (keyed && front[2*v->pitch+6] != raw_color) pc98_host_exit(17);

        for (int partial = 1; partial >= 0; --partial) {
            int rc = partial ? gfx2_present_draw(a, 0, x0+dx, y0+dy, 2, 2)
                             : gfx2_present_draw(a, 0, x0, y0, w, h);
            if (rc) pc98_host_exit(17);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    int inside = x >= dx && x < dx+2 && y >= dy && y < dy+2;
                    u8 expected = written[y][x] && (!partial || inside) ? written[y][x] : raw_color;
                    if (front[y*v->pitch+x] != expected) pc98_host_exit(17);
                }
        }
        unsigned before = transfers;
        if (gfx2_present_draw(a, 0, x0, y0, w, h) || transfers != before) pc98_host_exit(17);
        submit(a, gen, (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw, .sx=x0, .sy=y0,
                                 .sw=w, .sh=h, .pitch=w, .data=(u32)result});
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (result[y][x] != (written[y][x] ? written[y][x] : initial[y][x]))
                    pc98_host_exit(17);
    }
    unsigned before = transfers;
    u8 zero = 0;
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_MONO, .dst=draw, .dx=8, .dy=7, .dw=4, .dh=1,
        .fg={9,0}, .bg={0,GFX2_CX_TRANSPARENT}, .pitch=1, .data=(u32)&zero});
    if (gfx2_present_draw(a, 0, 8, 7, 4, 1) || transfers != before) pc98_host_exit(17);
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY, .flags=GFX2_F_SRCKEY,
        .src=sid, .dst=draw, .dx=8, .dy=7, .dw=4, .dh=1, .sw=4, .sh=1, .skey={7,9}});
    if (gfx2_present_draw(a, 0, 8, 7, 4, 1) || transfers != before) pc98_host_exit(17);
    /* Right/down overlap must use the original source, including keyed holes. */
    u8 source[3][6] = {{1,2,7,4,5,6},{9,7,11,12,13,14},{15,16,17,18,19,20}};
    u8 expected[3][6], result[3][6];
    kmemcpy(expected, source, sizeof(expected));
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 5; ++i)
            if (source[j][i] != 7) expected[j+1][i+1] = source[j][i];
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=6, .dh=3,
                             .pitch=6, .data=(u32)source});
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY,
        .flags=GFX2_F_SRCKEY, .src=draw, .dst=draw, .dx=1, .dy=1, .dw=5, .dh=2,
        .sw=5, .sh=2, .skey={7,7}});
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw, .sw=6, .sh=3,
                             .pitch=6, .data=(u32)result});
    if (memcmp(expected, result, sizeof(expected))) pc98_host_exit(20);
    if (gfx2_present_draw(a, 0, 0, 0, 6, 3)) pc98_host_exit(20);
    before = transfers;
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY, .src=draw,
        .dst=sid, .sx=1, .dw=3, .dh=2, .sw=3, .sh=2});
    if (gfx2_present_draw(a, 0, 0, 0, 6, 3) || transfers != before) pc98_host_exit(20);
    kmemset(result, 0xee, sizeof(result));
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_READBACK, .src=sid, .sw=3, .sh=2,
                             .pitch=6, .data=(u32)result});
    for (int j = 0; j < 2; ++j)
        if (memcmp(result[j], &expected[j][1], 3) || result[j][3] != 0xee) pc98_host_exit(20);
    if (gfx2_surface_free(sid)) pc98_host_exit(18);
}

static const u32 colors[] = {0x000103, 0x7f80fe, 0xff0000};
static const u32 effective[] = {0x000004, 0x7d82ff, 0xff0000};

static void check_colors(u32 a)
{
    static const u8 dac6[] = {0,0,1, 31,32,63, 63,0,0};
    u32 got[3];
    if (gfx2_palette_get(a, 20, 3, got) || memcmp(got, effective, sizeof(got)) ||
        memcmp(chip.dac + 3*20, dac6, sizeof(dac6))) pc98_host_exit(22);
}

static void set_colors(u32 a)
{
    u32 before[256], after[256];
    u8 dac_before[TRI_DAC_BYTES];
    if (gfx2_palette(a, 20, 3, colors)) pc98_host_exit(22);
    check_colors(a);
    if (gfx2_palette_get(a, 0, 256, before)) pc98_host_exit(22);
    kmemcpy(dac_before, chip.dac, sizeof(dac_before));
    if (gfx2_palette(a, 16, 2, colors) || gfx2_palette(a, 254, 2, colors) ||
        gfx2_palette_get(a, 0, 256, after)) pc98_host_exit(22);
    for (int i = 0; i < 256; ++i) {
        if (i == 16 || i == 17 || i >= 254) {
            int j = i < 18 ? i-16 : i-254;
            if (after[i] != effective[j] || memcmp(chip.dac+3*i, chip.dac+3*(20+j), 3))
                pc98_host_exit(22);
        } else if (before[i] != after[i] || memcmp(dac_before+3*i, chip.dac+3*i, 3))
            pc98_host_exit(22);
    }
    gfx_set_palette_hal(3, 3, 12, 3);
}

static void check_legacy_color(u32 a)
{
    u8 r, g, b;
    u32 got;
    palette_get(3, &r, &g, &b);
    if (r != 3 || g != 12 || b != 3 || gfx2_palette_get(a, 3, 1, &got) ||
        got != 0x35ca35 || chip.dac[9] != 13 || chip.dac[10] != 50 ||
        chip.dac[11] != 13) pc98_host_exit(22);
}

#ifndef TRI_HANDOFF
static u32 initial_colors[256];
#endif
#ifdef TRI_GE_TEST
static void check_layout(u32 a, u32 gen);
#endif

#define DIRECT_PARENT (TRI_PARENT_CASE == 2 || TRI_PARENT_CASE == 5)
#define CHANGE_FORMAT (TRI_PARENT_CASE == 3 || TRI_PARENT_CASE == 5)

static u32 guard_offset;

static void visit_child(u32 a, u32 gen)
{
    /* The GE layout case also lends a 565 mode (mode 3). */
    bool inherits_565 = resources.client_surface.format == TRI_FMT_RGB565;
    guard_offset = resources.client_bytes;
    gui = 1;
    appslot_gui_registration(1);
    AppSlot *child = appslot_at(APP_ID_MIN);
    child->state = APP_STATE_RUNNING;
    child->cpl3 = child->gui = 1;
    child->parent = APP_ID_SHELL;
    child->hdr_flags = OS32X_FLAG_GFX;
    child->exec_gen = 5;
    if (appslot_gfx_arm(1)) pc98_host_exit(19);
    appslot_gfx_commit(APP_ID_MIN);
    appslot_switch_to(APP_ID_MIN);
    if (TRI_PARENT_CASE == 4 && route_value != 2) pc98_host_exit(19);
    u32 request = TRI_PARENT_CASE == 4 ? GFX2_ENTER_BUILTIN | 1 : 1;
#ifndef TRI_HANDOFF
    unsigned writes = dac_data_writes;
#endif
    if (gfx_enter_for(APP_ID_MIN, request, &a, &gen))
        pc98_host_exit(TRI_PARENT_CASE == 2 ? 23 : 19);
#ifndef TRI_HANDOFF
    if (TRI_PARENT_CASE == 1) {
        u32 reset[256];
        if (dac_data_writes != writes + 768 ||
            gfx2_palette_get(a, 0, 256, reset) || memcmp(reset, initial_colors, sizeof(reset)))
            pc98_host_exit(19);
        for (unsigned i = 0; i < resources.client_bytes; ++i)
            if (resources.client[i] || trident_aperture[resources.display.off + i]) pc98_host_exit(19);
    }
#endif
    if (TRI_PARENT_CASE == 4) {
        if (route_value) pc98_host_exit(19);
        u32 done, fence;
        GFX2_Op fill = {.op=GFX2_OP_FILL, .dw=1, .dh=1, .fg.v=5, .rop=GFX2_ROP_PATCOPY};
        GFX2_SessionInfo session;
        if (gfx2_session_info(a, &session) || session.display_fmt != GFX2_FMT_PLANAR4 ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &fill.dst) ||
            gfx2_submit(a, &fill, 1, gen, &done, &fence) || done != 1 ||
            gfx2_present_draw(a, 0, 0, 0, 1, 1)) pc98_host_exit(19);
    }
    if (DIRECT_PARENT) {
        GFX2_SessionInfo info;
        if (gfx2_session_info(a, &info) || info.colors || info.lease_count || info.lease_mask ||
            info.display_fmt != GFX2_FMT_RGB565 || info.transfer_fmt != GFX2_FMT_RGB565)
            pc98_host_exit(23);
        u32 color = 0xff0000, saved[256];
        u8 rgb[] = {15,0,0};
        unsigned before = dac_data_writes;
        kmemcpy(saved, gfx2_pal, sizeof(saved));
        if (gfx2_palette_get(a, 3, 1, &color) != OS32_ERR_INVAL ||
            gfx2_palette_apply(a, 3, 1, &color) != OS32_ERR_NOSYS ||
            gfx_lease_palette(16, 0, rgb) != OS32_ERR_INVAL ||
            gfx_lease_palette(16, 1, rgb) != OS32_ERR_NOSYS) pc98_host_exit(23);
        gfx_set_palette_hal(3, 15, 0, 0);
        if (memcmp(saved, gfx2_pal, sizeof(saved)) || dac_data_writes != before)
            pc98_host_exit(23);
        u32 display;
        GFX2_SurfaceDesc desc;
        GFX2_ModeInfo mode;
        if (gfx2_active()->v1 != &gfx_backend_trident ||
            gfx2_palette_get(a, 0, 0, NULL) != 0 ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
            gfx2_surface_desc(display, &desc) ||
            gfx2_mode_get(a, 0, GFX2_FMT_RGB565, 1, &mode) ||
            desc.w != mode.w || desc.h != mode.h ||
            resources.client_surface.format != TRI_FMT_RGB565 ||
            last_mode_id != 8 || desc.pitch != resources.client_surface.pitch ||
            desc.pitch != (TRI_DIRECT ? 2048 : 1280) || resources.client_bytes != desc.pitch * 400 ||
            gfx2_active()->head[0].binding.screen.draw.pitch != 1280 ||
            gfx2_palette(a, 20, 3, (u32[]){0,0,0}) != OS32_ERR_NOSYS) pc98_host_exit(23);
        u32 draw;
        u16 red = 0;
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(23);
        u16 source = 0xf800;
        submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=1, .dh=1,
            .pitch=2, .data=(u32)&source});
        submit(a, gen, (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw, .sw=1, .sh=1,
            .pitch=2, .data=(u32)&red});
        if (red != 0xf800) pc98_host_exit(23);
        if (TRI_PARENT_CASE == 5 &&
            (gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 0, &mode) ||
             gfx2_mode_set(a, 0, 1, mode.id, display) ||
             gfx2_palette_get(a, 0, 0, NULL) != 256 ||
             resources.client_surface.format != TRI_FMT_INDEX8)) pc98_host_exit(6);
    }
#ifdef TRI_GE_TEST
    check_layout(a, gen);
#endif
    if (TRI_PARENT_CASE != 4) {
        int expected = inherits_565 && TRI_PARENT_CASE != 5 ? OS32_ERR_NOSYS : 0;
        if (gfx2_palette(a, 20, 3, (u32[]){0,0,0}) != expected) pc98_host_exit(19);
    }
    if (TRI_PARENT_CASE == 3) {
        u32 display;
        GFX2_ModeInfo mode;
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
            gfx2_mode_get(a, 0, GFX2_FMT_RGB565, 0, &mode) ||
            gfx2_mode_set(a, 0, 1, mode.id, display)) pc98_host_exit(6);
    }
#ifdef TRI_HANDOFF
    if (TRI_PARENT_CASE == 4 && (bridge.writes != 2 || bridge.dbc != 0x8f))
        pc98_host_exit(43);
#endif
    if (TRI_DIRECT && CHANGE_FORMAT) {
        if (resources.client_bytes > guard_offset) guard_offset = resources.client_bytes;
        trident_aperture[guard_offset] = 0xa5;
    }
    unsigned prior = applies, updates = full_updates;
    int stop = TRI_PARENT_CASE == 3 && !TRI_DIRECT ?
        gfx_exit_stop(APP_ID_MIN, 5) : gfx_leave_for(APP_ID_MIN, a);
#ifdef TRI_HANDOFF
    if (TRI_PARENT_CASE != 4 && (disables || restores || closes)) pc98_host_exit(48);
#endif
    if (stop || gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) != 1) {
#ifdef TRI_HANDOFF
        if (TRI_PARENT_CASE == 4) pc98_host_exit(50);
#endif
        pc98_host_exit(TRI_PARENT_CASE == 2 ? 23 : 19);
    }
    if (TRI_PARENT_CASE != 4 && applies != prior + CHANGE_FORMAT) pc98_host_exit(19);
    if (full_updates != updates + 1) pc98_host_exit(22);
    appslot_gfx_owner_exit(APP_ID_MIN);
    appslot_switch_to(APP_ID_SHELL);
}

static void parent_roundtrip(u32 a, u32 gen, u32 draw)
{
    pixels(a, gen, draw);
    u32 w = resources.display.width, h = resources.display.height;
    u32 pitch = resources.display.pitch;
    u8 *client = resources.client;
    u32 last = (h-1)*resources.client_surface.pitch + w-1;
    client[5] = 0x69;
    client[last] = 0xbc;
    visit_child(a, gen);
    const struct ledger_surface *sf = &ledger_surfaces[resources.client_sid];
    u32 raw;
    GFX2_SurfaceDesc desc;
    if (gfx2_active()->v1 != &gfx_backend_trident || resources.client != client ||
        dirty_queue.count || sf->width != w || sf->height != h ||
        sf->pitch != pitch || P2V(sf->first * PAGE_SIZE) != client ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &raw) || gfx2_surface_desc(raw, &desc) ||
        desc.w != sf->width || desc.h != sf->height || desc.pitch != sf->pitch ||
        desc.bytes != sf->npages * PAGE_SIZE || bb[0] != client ||
        gfx_backend_trident.bb_base != bb[0] || gfx_backend_trident.bb_pitch != sf->pitch ||
        gfx_backend_trident.bb_size != (u32)sf->pitch * sf->height || resources.display.width != w ||
        resources.display.height != h || resources.display.pitch != pitch ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(19);
    gen = gfx2_active()->gen;
    pixels(a, gen, draw);
    gfx2_dirty_mark(&gfx2_active()->head[0].binding, &(struct gfx2_rect){0,0,w,h});
    if (gfx2_present_draw(a, 0, 0, 0, w, h)) pc98_host_exit(19);
    static u8 result[TRI_HEIGHT][TRI_WIDTH];
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw, .sw=w, .sh=h,
                             .pitch=TRI_WIDTH, .data=(u32)result});
    const u8 *front = trident_aperture + resources.display.off;
    for (u32 y = 0; y < h; ++y) {
        if (memcmp(front+y*pitch, result[y], w)) pc98_host_exit(19);
        for (u32 x = 0; x < w; ++x) {
            u8 expected = 0;
            if (y >= h-2 && ((x >= 3 && x < 5) || (x >= 9 && x < 11)))
                expected = pixel_pattern[y-(h-2)][x < 5 ? x-3 : x-9];
            if (result[y][x] != expected) pc98_host_exit(19);
        }
    }
}

#ifdef TRI_LAYER_TEST
static void test_layer(u32 a, u32 display);
#endif

#ifdef TRI_BOOT_TEST
static struct pci_dev endpoint = {
    .bus=TRI_PCI_BUS, .dev=TRI_PCI_SLOT, .fn=TRI_PCI_FUNCTION,
    .vendor=TRI_PCI_VENDOR, .device=TRI_PCI_DEVICE, .command=PCI_CMD_MEM_ENABLE,
    .bar={TRI_BAR0_PHYS, TRI_BAR1_PHYS, 0xff800000}
};
static u32 near_bar, map_count;
static struct ledger_resource reserved[3];
int pci_get(u32 i, void *out)
{
    if (i > 1) return -1;
    *(struct pci_dev *)out = i ? (struct pci_dev){.bar={near_bar}} : endpoint;
    return 0;
}
u8 pci_cfg_read8(u32 bus, u32 dev, u32 fn, u32 reg) { return 0xd3; }
int pgalloc_range_has_ram(u32 first, u32 end) { return 0; }
u32 paging_live_addrspaces(void) { return 0; }
int ledger_device_commit(u32 group, const struct ledger_resource *r, u32 n, u32 *who, u32 *ids)
{
    if (group != DEVRES_GROUP_PCI(TRI_BDF) || n != 3) pc98_host_exit(28);
    for (u32 i = 0; i < n; ++i) {
        if (r[i].raw_bar != endpoint.bar[i] || r[i].bar != i || r[i].map_end ||
            r[i].width_basis != LEDGER_WB_BARLEN_UPPER) pc98_host_exit(28);
        reserved[i] = r[i];
        ids[i] = i;
    }
    *who = LEDGER_OWNER_FIXED_LAST + 1;
    return 0;
}
int paging_map_phys(u32 va, u32 pa, u32 n, u32 flags)
{
    if (++map_count > 2 || va != pa || flags != (PAGE_RW | PTE_PCD)) pc98_host_exit(28);
    return 0;
}
int ledger_resource_set_map(u32 rid, u32 first, u32 end)
{
    return rid < 2 && reserved[rid].decode_first == first && reserved[rid].decode_end == end;
}
static void boot_test(void)
{
    near_bar = TRI_BAR0_PHYS + 0x180000;
    if (trident_collect() || reserved[0].decode_end - reserved[0].decode_first != 256 ||
        reserved[2].decode_end != 0x100000 || !trident_map() || map_count) pc98_host_exit(28);
    near_bar = 0;
    endpoint.bar[0] += 0x1000000;
    if (trident_collect() || !trident_map() || map_count) pc98_host_exit(28);
    endpoint.bar[0] = TRI_BAR0_PHYS;
    if (trident_collect() || trident_map() || !resources.ready || map_count != 2 ||
        resources.decode_bytes != TRI_BAR0_DECODE_BYTES ||
        resources.mapped_bytes != TRI_BAR0_DECODE_BYTES ||
        resources.regs_bytes != TRI_REG_MAPPED_BYTES) pc98_host_exit(28);
}
#endif

#ifdef TRI_GE_TEST
static void test_ge(u32 a, u32 gen, u32 display);
#endif

void _start(void)
{
    pc98_base_init();
#ifdef TRI_BOOT_TEST
    boot_test();
#endif
    if (trident_fake_reset(&chip, trident_aperture, sizeof(trident_aperture), NULL, 0))
        pc98_host_exit(1);
    resources = chip.resources;
    resources.owner = LEDGER_OWNER_FIXED_LAST + 1;
    ledger_region_count = 1;
    ledger_regions[0] = (struct ledger_region){.first=TRI_BAR0_PHYS/PAGE_SIZE,
        .end=(TRI_BAR0_PHYS+sizeof(trident_aperture))/PAGE_SIZE, .cache=LEDGER_CACHE_UC,
        .type=LEDGER_R_DEVICE, .owner=resources.owner, .res_mask=1};
    resources.ready = true;
    resources.ram_fallback = !TRI_DIRECT;
    resources.configure = track_configure;
    bases[0] = TRI_BAR0_PHYS;
    TridentModuleContext context = {.backend=&gfx_backend_trident, .counters=&gfx_counters,
        .resources=&resources, .arm=arm, .height=&gfx_current_height, .flip=&gfx_flip_enabled, .page=&gfx_display_page,
        .display_owner=res_owner_get, .size=sizeof(context), .diagnostic_out=&diag};
#ifdef TRI_LAYER_TEST
    static const struct gfx_monitor_range range = {31, 81, 56, 76, 135000};
    if (!TRI_RAW_CURSOR) context.declared = &range;
#endif
    if (trident_module_init(&gfx_backend_trident, &context)) pc98_host_exit(1);
    gfx_set_backend_pref(LEDGER_SF_TRIDENT);
    u32 a, gen, draw, display;
#ifdef TRI_DECLINE
    gfx_prepare_backend();
    if (!resources.client || devres_current() != resources.owner) pc98_host_exit(31);
    gfx_shutdown();
    if (resources.client || devres_current() || !resources.ready) pc98_host_exit(31);
    gfx_backend_trident.mode_count = 0;
    gfx_prepare_backend();
    pc98_host_exit(resources.client || devres_current() != LEDGER_MAX_OWNERS ||
                   g_backend != &gfx_backend_pc98 ? 31 : 0);
#endif
    gfx_prepare_backend();
    gfx_client_to_gshell();
#ifdef TRI_GE_TEST
    diag->context->settings.ge = TRI_GE_TEST; /* The product default is on. */
#endif
#ifdef TRI_REALLOC_FAIL
    fail_page_alloc = page_allocs + 1;
    int fallback = gfx_enter_for(owner, 1, &a, &gen);
    pc98_host_exit(fallback || g_backend != &gfx_backend_pc98 || !gfx_is_started() ||
                   display_provider_preference() != LEDGER_SF_PC98 || gfx_backend_trident.bb_base ||
                   bb[0] != (u8 *)P2V(ledger_surfaces[0].first * PAGE_SIZE) ? 30 : 0);
#endif
    if (gfx_enter_for(owner, 1, &a, &gen) || gfx2_active()->v1 != &gfx_backend_trident)
        pc98_host_exit(2);
    if (!gfx_selected_selfcheck()) pc98_host_exit(33);
#ifdef TRI_BOOT_TEST
    struct trident_device *td = diag->context;
    if (td->write_gap_ns || td->write_gap_loops) pc98_host_exit(34);
    td->write_gap_lpt = 10000000;
    if (tri_present_override(td, TRI_PRESENT_DWORD_GAP, 80) || !td->write_gap_loops)
        pc98_host_exit(34);
    tri_present_clear(td);
    if (trident_backend_prepare() || td->write_gap_ns || td->write_gap_loops)
        pc98_host_exit(34);
#endif
    if (ledger_surfaces[resources.client_sid].owner != LEDGER_OWNER_GSHELL ||
        ledger_surfaces[resources.display_sid].owner != resources.owner || !gfx_is_started())
        pc98_host_exit(29);
    GFX2_SurfaceDesc desc;
    GFX2_ModeInfo m;
    u32 raw, old_draw;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &raw) ||
        gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 1, &m) || m.reserved) pc98_host_exit(6);
#ifdef TRI_LAYER_TEST
    test_layer(a, display);
#endif
#ifdef TRI_GE_TEST
    test_ge(a, gen, display);
#endif
    if (TRI_DIRECT) {
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(4);
        void *va;
        u32 pitch, done, f;
        GFX2_Op fill = {.op=GFX2_OP_FILL, .dst=display, .dw=1, .dh=1,
                        .fg.v=0x57, .rop=GFX2_ROP_PATCOPY};
        u8 *front = trident_aperture + resources.display.off;
        u8 before = *front;
        if (gfx2_submit(a, &fill, 1, gen, &done, &f) != OS32_ERR_BUSY || done ||
            gfx2_lock(display, GFX2_LOCK_READONLY, &va, &pitch) != OS32_ERR_BUSY ||
            *front != before) pc98_host_exit(26);
        GFX2_MaskedRop *masked = (GFX2_MaskedRop *)user_ok;
        *masked = (GFX2_MaskedRop){.h={GFX2_EXT_MASKED_ROP, sizeof(*masked)},
                                   .op=fill, .planemask=0xff};
        masked->op.fg.v = 0x63;
        if (gfx2_extended(a, gen, &masked->h) != OS32_ERR_BUSY ||
            gfx2_lock(display, 0, &va, &pitch) != OS32_ERR_BUSY ||
            *front != before) pc98_host_exit(27);
        if (gfx2_lock(raw, GFX2_LOCK_DISCARD, &va, &pitch) != OS32_ERR_BUSY) pc98_host_exit(11);
        if (gfx_leave_for(owner, a) || gfx_enter_for(owner, 1, &a, &gen) ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &raw)) pc98_host_exit(12);
        check_lock(a, display, raw, m.id);
        if (gfx_leave_for(owner, a) || gfx_enter_for(owner, 1, &a, &gen) ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display)) pc98_host_exit(12);
        check_lock(a, display, display, m.id);
        if (gfx_leave_for(owner, a) || gfx_enter_for(owner, 1, &a, &gen) ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display)) pc98_host_exit(12);
    }
    u8 edid[128];
    kmemset(edid, 0x97, sizeof(edid));
    GFX2_ConnectorInfo conn;
    GFX2_Caps caps;
    u32 seen = 319;
    if (gfx2_connector_info(a, 0, &conn) || conn.edid_blocks ||
        gfx2_caps(a, &caps, sizeof(caps)) || caps.gamma_bits || caps.vblank_irq || caps.flip_vblank ||
        gfx2_connector_edid(a, 0, 0, edid) != OS32_ERR_NOSYS ||
        gfx2_connector_edid(a, 0, 1, edid) != OS32_ERR_INVAL ||
        gfx2_vblank_wait(a, 0, 0, 1, &seen) || seen != 1 ||
        gfx2_vblank_wait(a, 0, seen, 1, &seen) || seen != 2)
        pc98_host_exit(13);
    static u16 gamma[3*256];
    if (gfx2_gamma(a, 0, gamma) != OS32_ERR_NOSYS ||
        gfx2_dpms(a, 0, GFX2_DPMS_OFF) ||
        gfx2_vblank_wait(a, 0, seen, 1, &seen) != OS32_ERR_TIMEOUT ||
        gfx2_dpms(a, 0, GFX2_DPMS_ON) ||
        gfx2_dpms(a, 0, GFX2_DPMS_OFF+1) != OS32_ERR_INVAL) pc98_host_exit(13);
    for (unsigned i = 0; i < sizeof(edid); ++i) if (edid[i] != 0x97) pc98_host_exit(13);

    u32 palette[256];
    if (gfx2_palette_get(a, 0, 256, palette)) pc98_host_exit(21);
    for (unsigned i = 0; i < 256; ++i) {
        u32 color = 0;
        for (int c = 0; c < 3; ++c)
            color = (color << 8) | ((chip.dac[3*i+c]*255u+31)/63);
        if (palette[i] != color) pc98_host_exit(21);
    }
    kmemcpy(initial_colors, palette, sizeof(palette));
    set_colors(a);
    check_legacy_color(a);
    if (TRI_PARENT_CASE) {
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(19);
        if (DIRECT_PARENT) {
            if (gfx2_mode_get(a, 0, GFX2_FMT_RGB565, 1, &m) ||
                gfx2_mode_set(a, 0, 1, m.id, display)) pc98_host_exit(6);
        }
        if (TRI_PARENT_CASE == 1 || TRI_PARENT_CASE == 3 || TRI_PARENT_CASE == 5) {
            /* The fake normally blocks register-mediated LFB stores until the
             * separate PC-98 initialization trace has been accepted. Model a live BAR. */
            chip.pc98_initialized = true;
            resources.client[3] = 0x32;
            trident_aperture[resources.display.off + 7] = 0x57;
        }
        if (!TRI_DIRECT && TRI_PARENT_CASE == 1) gfx_v86_return();
        u32 parent_pitch = resources.client_surface.pitch;
        const struct ledger_surface *sf = &ledger_surfaces[resources.client_sid];
        u32 used = parent_pitch * sf->height;
        u32 last = used - parent_pitch + sf->width * (DIRECT_PARENT ? 2 : 1) - 1;
        struct gfx2_binding *b = &gfx2_active()->head[0].binding;
        struct gfx2_rect mark = {12, 0, 1, 1};
        u8 pixel[2] = {31, 32};
        if (b->ops->rows(b->screen.ctx, 1, &mark, pixel, 2)) pc98_host_exit(19);
        resources.client[last] = 0xbc;
        unsigned prepared = provisional_index8;
        visit_child(a, gen);
        if ((TRI_PARENT_CASE == 2 || TRI_PARENT_CASE == 3) && provisional_index8 != prepared + 1)
            pc98_host_exit(23);
        sf = &ledger_surfaces[resources.client_sid];
        if (TRI_DIRECT && CHANGE_FORMAT &&
            trident_aperture[guard_offset] != 0xa5) pc98_host_exit(19);
        b = &gfx2_active()->head[0].binding;
        pixel[0] = pixel[1] = 0;
        const GfxMode *selected = gfx_backend_trident.selected_mode;
        if (!selected || selected->hw_mode != last_mode_id || selected->pitch != parent_pitch ||
            selected->format != (DIRECT_PARENT ? GFX_FMT_RGB565 : GFX_FMT_PACKED8) ||
            sf->format != selected->format || (u32)sf->pitch * sf->height != used || !b->alias ||
            b->ops->rows(b->screen.ctx, 1, &mark, (u8[]){31,32}, 2) ||
            b->ops->rows(b->screen.ctx, 0, &mark, pixel, 2) || pixel[0] != 31 ||
            (DIRECT_PARENT && (pixel[1] != 32 || b->screen.draw.pitch != 1280)) ||
            last_mode_id != (DIRECT_PARENT ? 8 : 1)) pc98_host_exit(19);
        if (route_value != 2 || display_provider_preference() != LEDGER_SF_TRIDENT) pc98_host_exit(19);
        if (gfx2_active()->v1 != &gfx_backend_trident ||
            gfx2_palette_get(a, 0, 0, NULL) != (DIRECT_PARENT ? 0 : 256))
            pc98_host_exit(23);
        if (DIRECT_PARENT) {
            if (gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
                gfx2_surface_desc(display, &desc) || desc.w != m.w || desc.h != m.h ||
                desc.pitch != parent_pitch ||
                gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 0, &m) ||
                gfx2_mode_set(a, 0, 1, m.id, display)) pc98_host_exit(6);
        }
        check_colors(a);
        check_legacy_color(a);
        pc98_host_exit(0);
    }
    u8 *front = trident_aperture + resources.display.off;
    resources.client[3] = 0xc4;
    gfx_backend_trident.present_rect(3, 0, 1, 1);
    if (front[3] != 0xc4) pc98_host_exit(4);
    draw = ~0u;
    unsigned modes = mode_calls, before = transfers;
    fail_page_alloc = page_allocs + 1;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) != OS32_ERR_NOSPC ||
        draw != ~0u || front[3] != 0xc4 || mode_calls != modes || transfers != before ||
        gfx2_surface_desc(display, &desc)) pc98_host_exit(4);
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) || gfx2_surface_desc(draw, &desc) ||
        desc.pool != GFX2_POOL_SYSMEM || front[3] != 0xc4 ||
        mode_calls != modes || transfers != before) pc98_host_exit(4);
    {
        struct gfx2_adapter *adapter = gfx2_active();
        void *ctx = adapter->head[0].binding.screen.ctx;
        int y = resources.display.height - 1, x = resources.display.width - 1;
        u8 *last = front + y * resources.display.pitch;
        u8 span[] = {17, 23, 42};
        u8 prior[2048];
        kmemcpy(prior, last, x + 1);
        kmemset(last, 0x55, x + 1);
        if (adapter->v1->native_ops->front_row(ctx, 3, y, 3, span) ||
            adapter->v1->native_ops->front_row(ctx, x, y, 1, span + 2))
            pc98_host_exit(4);
        for (int i = 0; i <= x; ++i)
            if (last[i] != (i == x ? 42 : i >= 3 && i < 6 ? span[i-3] : 0x55))
                pc98_host_exit(4);
        kmemcpy(last, prior, x + 1);
        before = transfers;
    }
    u8 byte = 0xff;
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw, .sx=3, .sw=1, .sh=1,
                             .pitch=1, .data=(u32)&byte});
    if (byte) pc98_host_exit(4);

    byte = 0xd5;
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=draw, .dx=3, .dw=1, .dh=1,
                             .pitch=1, .data=(u32)&byte});
    unsigned allocs = page_allocs, frees = page_frees;
    u32 same, lock_pitch;
    void *lock_va;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &raw) ||
        gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 0, &m) ||
        gfx2_mode_set(a, 0, 1, m.id, display) || mode_calls != modes ||
        page_allocs != allocs || page_frees != frees || transfers != before ||
        gfx2_active()->gen != gen || front[3] != 0xc4 ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &same) || same != display ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &same) || same != raw ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &same) || same != draw ||
        gfx2_present_draw(a, 0, 3, 0, 1, 1) || front[3] != byte ||
        gfx2_mode_set(a, 0, 1, m.id, draw) != OS32_ERR_INVAL || mode_calls != modes ||
        gfx2_flip(a, 0, draw, 0, 1) != OS32_ERR_INVAL ||
        gfx2_lock(draw, 0, &lock_va, &lock_pitch) != OS32_ERR_NOSYS ||
        gfx2_lock(draw, GFX2_LOCK_READONLY, &lock_va, &lock_pitch) != OS32_ERR_NOSYS ||
        gfx2_lock(draw, GFX2_LOCK_DISCARD, &lock_va, &lock_pitch) != OS32_ERR_NOSYS) pc98_host_exit(6);
    struct gfx2_binding *binding = &gfx2_active()->head[0].binding;
    /* exchange_row reads the software composite back from the front buffer. */
    u32 features = diag->context->mode.features;
    diag->context->mode.features &= ~TRI_CAP_VIDEO;
    if (!exchange_row(a,display,3,0,front,packed_pixel,byte,0)) pc98_host_exit(39);
    diag->context->mode.features = features;
    u32 contrast[] = {0, 0xffffff};
    power_ready = trident_power;
    if (!mode_entry(a, display, 1) || gfx2_palette(a, 0, 2, contrast)) pc98_host_exit(13);
    const u32 formats[] = {GFX2_FMT_INDEX8, GFX2_FMT_RGB565, GFX2_FMT_XRGB8888};
    for (unsigned i = 0; i < 3; ++i) {
        if (!!gfx_backend_trident.fill_rect != (TRI_DIRECT && i == 0) ||
            !!gfx_backend_trident.blit != (TRI_DIRECT && i == 0)) pc98_host_exit(13);
        pixels(a, gen, draw);
        if (i) packed_rows(a, gen, draw);
        window_copy(a, gen, formats[i]);
        if (i == 0) sparse_copy(a, gen, draw);
        else {
            unsigned before = dac_data_writes;
            if (gfx2_palette_get(a, 0, 0, NULL) != 0 ||
                gfx2_palette(a, 20, 3, colors) != OS32_ERR_NOSYS ||
                dac_data_writes != before) pc98_host_exit(22);
        }
        if (gfx2_mode_get(a, 0, formats[(i+1)%3], i % 2 + 1, &m) ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &raw)) pc98_host_exit(6);
        old_draw = draw;
        if (i == 1) {
            struct layer_head *old = binding->layers;
            if (edge_video(old,(GXRect){3,370,1,1})) pc98_host_exit(6);
            fail_page_alloc = page_allocs + 1;
            reevaluations = 0;
            if (gfx2_mode_set(a,0,1,m.id,display) != OS32_ERR_NOSPC || reevaluations ||
                binding->layers != old || !old->current[0].box.w) pc98_host_exit(6);
        }
        reevaluations = 0;
        if (gfx2_mode_set(a, 0, 1, m.id, display) ||
            gfx2_surface_desc(raw, &desc) != OS32_ERR_STALE ||
            gfx2_surface_desc(display, &desc) != OS32_ERR_STALE ||
            gfx2_surface_desc(old_draw, &desc) != OS32_ERR_STALE ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
            gfx2_surface_desc(display, &desc) || desc.w != m.w || desc.h != m.h ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(6);
        if (reevaluations != 1 || reevaluated != binding->layers) pc98_host_exit(6);
        if (i == 1 && binding->layers->current[0].box.w) pc98_host_exit(6);
        if (i == 2 && (!binding->layers->current[0].box.w ||
            trident_aperture[resources.display.off+370*resources.display.pitch+3] != 1 ||
            layer_set(binding->layers,0,&(struct layer_candidate){0},1000000))) pc98_host_exit(6);
        const struct ledger_surface *sf = &ledger_surfaces[resources.client_sid];
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &raw) ||
            gfx2_surface_desc(raw, &desc) || desc.w != sf->width || desc.h != sf->height ||
            desc.pitch != sf->pitch || desc.bytes != sf->npages * PAGE_SIZE ||
            gfx2_surface_desc(display, &desc) || desc.pitch != sf->pitch ||
            desc.bytes != sf->npages * PAGE_SIZE || bb[0] != resources.client ||
            gfx_backend_trident.bb_base != bb[0] || gfx_backend_trident.bb_pitch != sf->pitch ||
            gfx_backend_trident.bb_size != desc.bytes) pc98_host_exit(6);
        struct gfx_kernel_fb fb;
        if (gfx_kernel_framebuffer(&fb) || fb.width != m.w || fb.height != m.h)
            pc98_host_exit(6);
        u32 x = fb.width - 1, y = fb.height - 1;
        u32 off = fb.pitch*y + resources.display.cpp*x;
        fb.planes[0][off] = 0xb4;
        gfx_add_dirty_rect(x, y, 1, 1);
        gfx_present_dirty();
        if (resources.client[off] != 0xb4 || trident_aperture[off] != 0xb4) pc98_host_exit(6);
    }
    if (gfx2_palette_get(a, 0, 0, NULL) != 256) pc98_host_exit(22);
    check_colors(a);
    if (!TRI_DIRECT) {
        parent_roundtrip(a, gen, draw);
        check_colors(a);
        gen = gfx2_active()->gen;
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display)) pc98_host_exit(19);
    }
    if (gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 0, &m)) pc98_host_exit(6);
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &raw)) pc98_host_exit(14);
    front = trident_aperture + resources.display.off;
    byte = 0x8a;
    resources.client[3] = 0xc4;
    gfx_backend_trident.present_rect(3, 0, 1, 1);
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=draw, .dx=3, .dw=1, .dh=1,
                             .pitch=1, .data=(u32)&byte});
    modes = mode_calls;
    before = transfers;
    allocs = page_allocs;
    frees = page_frees;
    fail_stop = 1;
    if (gfx2_mode_set(a, 0, 1, m.id, display) != OS32_ERR_BUSY ||
        mode_calls != modes || page_allocs != allocs+2 || page_frees != frees+2 ||
        transfers != before || front[3] != 0xc4 ||
        gfx2_active()->gen != gen || gfx2_active()->state != GFX2_AD_OK ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &same) || same != display ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &same) || same != raw ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &same) || same != draw) pc98_host_exit(14);
    fail_stop = 0;
    if (gfx2_present_draw(a, 0, 3, 0, 1, 1) || front[3] != byte) pc98_host_exit(14);

    fail_reset = 1;
    if (gfx2_mode_set(a, 0, 1, m.id, display) != OS32_ERR_IO ||
        gfx2_active()->state != GFX2_AD_LOST || gfx2_active()->gen == gen) pc98_host_exit(15);
    fail_reset = 0;
    if (gfx2_mode_set(a, 0, 1, m.id, display) != OS32_ERR_IO || gfx2_active()->state != GFX2_AD_LOST ||
        gfx_leave_for(owner, a) || gfx_enter_for(owner, 1, &a, &gen) ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(16);
    old_draw = draw;
    frees = page_frees;
    if (gfx_leave_for(owner, a) || page_frees != frees+2 ||
        gfx2_surface_desc(old_draw, &desc) != OS32_ERR_STALE ||
        gfx_enter_for(owner, 1, &a, &gen) || page_frees != frees+2 ||
        gfx2_surface_desc(old_draw, &desc) != OS32_ERR_STALE ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(16);
    pc98_host_exit(0);
}
