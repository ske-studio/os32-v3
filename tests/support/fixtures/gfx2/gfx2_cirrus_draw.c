#include "overlay_row.h"
#include "layer_private.h"
#define GFX2_PC98_DEFINE_BASE
#include "gfx2_pc98_base.inc"
#include "sys/dev/video/cirrus/cirrus_module.h"
#include "sys/dev/video/cirrus/cirrus_draw.h"
#include "sys/dev/video/cirrus/wab_cirrus.h"

static u8 vram[1024 * 1024] __attribute__((aligned(PAGE_SIZE)));
static u8 gr[256], gr_index, seq_index, seq_key, colors[256][3], dac_entry, component;
static unsigned dac_writes, starts, busy_after, relay_on, route_writes, route_changes;
enum { DIRTY_BYTES = ((CIRRUS_WIDTH + 7) / 8) * CIRRUS_HEIGHT };
static u8 saved_vis[CIRRUS_SURFACE_SIZE];
GfxBackend gfx_backend_cirrus;
volatile u32 tick_count;
int cirrus_module_init(GfxBackend *, const CirrusModuleContext *);
int cirrus_identify(void) { return 1; }
int np2_detect(void) { return 1; }
#include "sys/platform/pc98/video/cirrus/wab_glue_xe10.h"
#include "sys/platform/pc98/wab_xe10.h"

void __real_pc98_host_out(unsigned port, unsigned value);
void __wrap_pc98_host_out(unsigned port, unsigned value)
{
    static unsigned index;
    unsigned on;
    if (port == WAB_XE10_INDEX_PORT) {
        index = value;
        return;
    }
    if (port == WAB_XE10_POS102_PORT) {
        /* NP21/W では Cirrus の I/O 有効化で外部出力になる。 */
        if ((CIRRUS_CASE == 5 || CIRRUS_CASE == 6) && (route_writes || value != WAB_XE10_POS102_ENABLE))
            pc98_host_exit(21);
        on = !!(value & WAB_XE10_POS102_ENABLE);
    } else if (port == WAB_XE10_DATA_PORT) {
        if (index != WAB_XE10_REG_RELAY) return;
        if ((CIRRUS_CASE == 5 || CIRRUS_CASE == 6) && (!route_writes || value !=
            (CIRRUS_CASE == 5 && route_writes % 2 ? WAB_XE10_RELAY_ACCEL : 0))) pc98_host_exit(21);
        on = !!(value & WAB_XE10_RELAY_ACCEL);
    } else {
        __real_pc98_host_out(port, value);
        return;
    }
    route_writes++;
    route_changes += on != relay_on;
    relay_on = on;
}

static void check_route(unsigned writes, unsigned changes, unsigned on)
{
    if (route_writes != writes || route_changes != changes || relay_on != on)
        pc98_host_exit(21);
}
void *__real_pc98_host_window(u32 address);
void *__wrap_pc98_host_window(u32 address)
{
    if (address - (u32)vram < sizeof(vram)) return (void *)address;
    return __real_pc98_host_window(address);
}
u32 __real_pc98_host_physical(const volatile void *p);
u32 __wrap_pc98_host_physical(const volatile void *p)
{
    if ((u32)p - (u32)vram < sizeof(vram)) return (u32)p;
    return __real_pc98_host_physical(p);
}
static unsigned word(unsigned index) { return gr[index] | gr[index+1] << 8; }
static void blt(void)
{
    int dst = word(0x28) | gr[0x2a] << 16, src = word(0x2c) | gr[0x2e] << 16;
    int direction = gr[0x30] & 1 ? -1 : 1;
    if (++starts == busy_after) return;
    for (int y = 0; y <= word(0x22); ++y)
        for (int x = 0; x <= word(0x20); ++x) {
            unsigned d = dst + direction * (y * word(0x24) + x);
            unsigned s = src + direction * (y * word(0x26) + x);
            if (d >= sizeof(vram) || (!(gr[0x30] & 0x40) && s >= sizeof(vram))) pc98_host_exit(3);
            vram[d] = gr[0x30] & 0x40 ? gr[1] : vram[s];
        }
}
static void chip_out(u16 port, u8 value)
{
    switch (port) {
    case VGA_SEQ_IDX: seq_index = value; break;
    case VGA_SEQ_DATA: if (seq_index == 6) seq_key = value; break;
    case VGA_GRC_IDX: gr_index = value; break;
    case VGA_GRC_DATA:
        if (gr_index == 0x31 && value == 2 && !gr[0x31]) blt();
        gr[gr_index] = value;
        break;
    case VGA_DAC_WIDX: dac_entry = value; component = 0; break;
    case VGA_DAC_DATA: ++dac_writes; colors[dac_entry][component++] = value; break;
    }
}
static u8 chip_in(u16 port)
{
    if (port == VGA_SEQ_DATA && seq_index == 6) return seq_key == 0x12 ? 0x12 : 0x0f;
    if (port == VGA_GRC_DATA && gr_index == 0x31 && busy_after && starts >= busy_after) return 1;
    if (port == VGA_GRC_DATA) return gr[gr_index];
    return 0;
}
static void present_clean(u32 a, int error)
{
    unsigned before = starts;
    if (gfx2_present_draw(a, 0, 0, 0, CIRRUS_WIDTH, CIRRUS_HEIGHT) ||
        before != starts) pc98_host_exit(error);
}

enum { RX = 40, RY = 20, RW = 16, RH = 8 };
static void submit(u32 a, u32 gen, GFX2_Op op, int error)
{
    u32 done, fence;
    if (gfx2_submit(a, &op, 1, gen, &done, &fence) || done != 1 || fence)
        pc98_host_exit(error);
}

static void put_area(u32 a, u32 gen, u32 draw, u8 *pixels, int error)
{
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=draw, .dx=RX, .dy=RY,
           .dw=RW, .dh=RH, .pitch=RW, .data=(u32)pixels}, error);
    if (gfx2_present_draw(a, 0, 0, 0, CIRRUS_WIDTH, CIRRUS_HEIGHT)) pc98_host_exit(error);
}

static void check_area(u32 a, u32 gen, u32 draw, const u8 *expected, int error)
{
    u8 read[RW*RH];
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw, .sx=RX, .sy=RY,
           .sw=RW, .sh=RH, .pitch=RW, .data=(u32)read}, error);
    if (memcmp(read, expected, sizeof(read))) pc98_host_exit(error);
}

static void sparse(u32 a, u32 gen, u32 draw, int keyed)
{
    const int error = keyed ? 16 : 15;
    const int x0 = keyed ? 5 : 2, y0 = keyed ? 2 : 1;
    const u8 value = keyed ? 9 : 200;
    const u8 written[4] = {keyed ? 2*RW+6 : RW+2, keyed ? 3*RW+5 : 2*RW+3,
                           keyed ? 2*RW+8 : RW+4, keyed ? 3*RW+8 : 2*RW+5};
    u8 expected[RW*RH], visible[RW*RH], bits[2] = {0xa0, 0x50};
    u32 sid;
    u8 *front = vram + RY*CIRRUS_PITCH + RX;
    for (unsigned i = 0; i < sizeof(expected); ++i) expected[i] = 100+i;
    if (keyed) expected[written[0]] = 9;
    put_area(a, gen, draw, expected, error);
    for (int y = 0; y < RH; ++y)
        if (memcmp(front+y*CIRRUS_PITCH, expected+y*RW, RW)) pc98_host_exit(error);

    GFX2_Op op = {.op=GFX2_OP_MONO, .dst=draw, .dx=RX+x0, .dy=RY+y0, .dw=8, .dh=2,
                  .fg={200,0}, .bg={0,GFX2_CX_TRANSPARENT}, .pitch=1, .data=(u32)bits};
    if (keyed) {
        u8 source[3][7] = {{7,9,7,9,0xee,0xee,0xee},
                           {9,7,7,9,0xee,0xee,0xee},
                           {7,7,7,7,0xee,0xee,0xee}};
        GFX2_SurfaceDesc desc;
        if (gfx2_surface_create(a, 7, 3, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                GFX2_USE_RENDER2D, &sid) ||
            gfx2_surface_desc(sid, &desc) || desc.pitch != 8) pc98_host_exit(error);
        submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=sid, .dw=7, .dh=3,
               .data=(u32)source, .pitch=7}, error);
        op = (GFX2_Op){.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY, .flags=GFX2_F_SRCKEY,
                       .dst=draw, .src=sid, .dx=RX+x0, .dy=RY+y0, .dw=4, .dh=3,
                       .sw=4, .sh=3, .skey={7,7}};
    }
    submit(a, gen, op, error);
    gfx_backend_cirrus.present_rect(RX, RY, RW, RH);
    kmemset(visible, 0xa7, sizeof(visible));
    for (int y = 0; y < RH; ++y)
        if (memcmp(front+y*CIRRUS_PITCH, visible+y*RW, RW)) pc98_host_exit(error);
    if (gfx2_present_draw(a, 0, RX+x0, RY+y0, 2, 2)) pc98_host_exit(error);
    visible[written[0]] = visible[written[1]] = value;
    for (int y = 0; y < RH; ++y)
        if (memcmp(front+y*CIRRUS_PITCH, visible+y*RW, RW)) pc98_host_exit(error);
    if (gfx2_present_draw(a, 0, 0, 0, CIRRUS_WIDTH, CIRRUS_HEIGHT)) pc98_host_exit(error);
    visible[written[2]] = visible[written[3]] = value;
    for (int y = 0; y < RH; ++y)
        if (memcmp(front+y*CIRRUS_PITCH, visible+y*RW, RW)) pc98_host_exit(error);
    present_clean(a, error);
    for (unsigned i = 0; i < sizeof(written); ++i) expected[written[i]] = value;
    check_area(a, gen, draw, expected, error);
    if (keyed) {
        op.sy = 2;
        op.sh = op.dh = 1;
        submit(a, gen, op, error);
        present_clean(a, error);
        if (gfx2_surface_free(sid)) pc98_host_exit(error);
    } else {
        bits[0] = bits[1] = 0;
        submit(a, gen, op, error);
        present_clean(a, error);
    }
}

static void copy_area(u32 a, u32 gen, u32 draw)
{
    enum { COPY_W = 3, COPY_H = 2, READ_PITCH = COPY_W + 1, GUARD = 0xa7 };
    u8 original[RW*RH], expected[RW*RH], sentinel[COPY_H][COPY_W];
    u8 result[COPY_H][READ_PITCH];
    u32 sid, done, fence;
    for (unsigned i = 0; i < sizeof(original); ++i) original[i] = 100+i;
    original[RW+1] = original[2*RW+2] = 7;
    put_area(a, gen, draw, original, 17);
    kmemcpy(expected, original, sizeof(expected));
    for (int y = 1; y <= 4; ++y)
        for (int x = 1; x <= 5; ++x)
            if (original[y*RW+x] != 7) expected[(y+1)*RW+x+1] = original[y*RW+x];
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY, .flags=GFX2_F_SRCKEY,
           .src=draw, .dst=draw, .dx=RX+2, .dy=RY+2, .sx=RX+1, .sy=RY+1, .dw=5, .dh=4,
           .sw=5, .sh=4, .skey={7,7}}, 17);
    check_area(a, gen, draw, expected, 17);
    if (gfx2_present_draw(a, 0, 0, 0, CIRRUS_WIDTH, CIRRUS_HEIGHT) ||
        gfx2_surface_create(a, COPY_W, COPY_H, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &sid))
        pc98_host_exit(18);
    kmemset(sentinel, GUARD, sizeof(sentinel));
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=sid, .dw=COPY_W, .dh=COPY_H,
           .data=(u32)sentinel, .pitch=COPY_W}, 18);
    unsigned before = starts;
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY, .src=draw, .dst=sid,
           .sx=RX+1, .sy=RY, .dw=COPY_W, .dh=COPY_H, .sw=COPY_W, .sh=COPY_H}, 18);
    if (starts != before) pc98_host_exit(18);
    present_clean(a, 18);
    kmemset(result, GUARD, sizeof(result));
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_READBACK, .src=sid, .sw=COPY_W, .sh=COPY_H,
           .data=(u32)result, .pitch=READ_PITCH}, 18);
    for (int y = 0; y < COPY_H; ++y)
        if (memcmp(result[y], expected+y*RW+1, COPY_W) || result[y][COPY_W] != GUARD)
            pc98_host_exit(18);
    GFX2_Op invert = {.op=GFX2_OP_FILL, .rop=0x55, .dst=draw, .dx=RX, .dy=RY, .dw=1, .dh=1};
    if (gfx2_submit(a, &invert, 1, gen, &done, &fence) || done != 1 || fence ||
        gfx2_surface_free(sid)) pc98_host_exit(18);
}

static void window_and_copy(u32 a, u32 gen)
{
    u32 sid;
    GFX2_SurfaceDesc desc;
    u8 data[2][4] = {{11,12,13,0xee}, {14,15,16,0xee}};
    if (gfx2_surface_create(a, 3, 2, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &sid) || gfx2_surface_desc(sid, &desc))
        pc98_host_exit(13);
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA,.dst=sid,.dw=3,.dh=2,
           .data=(u32)data,.pitch=4}, 13);
    if (gfx2_bind_window(1, a, gen, sid, desc.gen, 3, 2) ||
        gfx2_copy_window(1, (GXRect){1,0,2,2}, 31, 7) ||
        gfx2_present_draw(a, 0, 31, 7, 2, 2) || gfx2_unbind_window(1) ||
        vram[7*CIRRUS_PITCH+30] != 0xa7 || vram[7*CIRRUS_PITCH+31] != 12 ||
        vram[8*CIRRUS_PITCH+32] != 16) pc98_host_exit(13);
    if (gfx2_surface_free(sid)) pc98_host_exit(13);
}

static void check_zero(const u8 *p, int error)
{
    for (unsigned i = 0; i < CIRRUS_SURFACE_SIZE; ++i)
        if (p[i]) pc98_host_exit(error);
}

static void check_colors(u32 a)
{
    static const u32 expected[] = {0x000004, 0x7d82ff, 0xff0000};
    static const u8 dac6[][3] = {{0,0,1}, {31,32,63}, {63,0,0}};
    u32 got[3];
    if (gfx2_palette_get(a, 20, 3, got) || memcmp(got, expected, sizeof(got)) ||
        memcmp(colors + 20, dac6, sizeof(dac6))) pc98_host_exit(11);
}

static void check_legacy(u32 a)
{
    u8 r, g, b;
    u32 c;
    palette_get(3, &r, &g, &b);
    if (r != 3 || g != 12 || b != 3 || gfx2_palette_get(a, 3, 1, &c) || c != 0x35ca35 ||
        memcmp(colors[3], (u8[]){13,50,13}, 3)) pc98_host_exit(11);
}

static void palette_cases(u32 a)
{
    u32 input[] = {0x000103, 0x7f80fe, 0xff0000};
    u32 before[256], after[256];
    u8 physical[256][3];
    if (gfx2_palette(a, 20, 3, input)) pc98_host_exit(11);
    check_colors(a);
    if (gfx2_palette_get(a, 0, 256, before)) pc98_host_exit(11);
    kmemcpy(physical, colors, sizeof(colors));
    for (int i = 0; i < 2; ++i) {
        u32 first = i ? 254 : 16;
        if (gfx2_palette(a, first, 2, input) || gfx2_palette_get(a, 0, 256, after))
            pc98_host_exit(11);
        before[first] = 0x000004;
        before[first+1] = 0x7d82ff;
        kmemcpy(physical[first], (u8[]){0,0,1,31,32,63}, 6);
        if (memcmp(before, after, sizeof(after)) || memcmp(physical, colors, sizeof(colors)))
            pc98_host_exit(11);
    }
    gfx_set_palette_hal(3, 3, 12, 3);
    check_legacy(a);
}

static int refuse_alias;
static unsigned releases;
int __real_gfx2_surf_alias(struct gfx2_adapter *, const struct gfx2_alias_desc *, struct gfx2_surf **);
int __wrap_gfx2_surf_alias(struct gfx2_adapter *a, const struct gfx2_alias_desc *d, struct gfx2_surf **s)
{
    if (refuse_alias && d->role == GFX2_ROLE_DRAW) {
        if (releases != 1 || a->head[0].binding.ops) pc98_host_exit(19);
        refuse_alias = 0;
        return OS32_ERR_FULL;
    }
    return __real_gfx2_surf_alias(a, d, s);
}
void __real_cirrus_draw_release(void *);
void __wrap_cirrus_draw_release(void *ctx)
{
    ++releases;
    __real_cirrus_draw_release(ctx);
}

static void parent_roundtrip(u32 a, u32 parent_gen, const u32 *defaults)
{
    const int paint = CIRRUS_CASE == 4;
    u8 pixels[RW*RH];
    u32 draw;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(19);
    if (paint) {
        for (unsigned i = 0; i < sizeof(pixels); ++i) pixels[i] = i + 1;
        put_area(a, parent_gen, draw, pixels, 19);
        kmemcpy(saved_vis, vram, sizeof(saved_vis));
    }
    AppSlot *child = appslot_at(APP_ID_MIN);
    child->state = APP_STATE_RUNNING;
    child->cpl3 = child->gui = 1;
    child->parent = APP_ID_SHELL;
    child->hdr_flags = OS32X_FLAG_GFX;
    child->exec_gen = 5;
    if (appslot_gfx_arm(1)) pc98_host_exit(19);
    appslot_gfx_commit(APP_ID_MIN);
    appslot_switch_to(APP_ID_MIN);
    u32 child_a, gen, white = 0xffffff;
    releases = dac_writes = 0;
    if (CIRRUS_CASE == 7) {
        refuse_alias = 1;
        if (gfx_enter_for(APP_ID_MIN, 1, &child_a, &gen) != OS32_ERR_NOSPC ||
            refuse_alias || releases != 1 ||
            gfx2_active()->head[0].binding.screen.ctx != vram + CIRRUS_DRAW_OFF)
            pc98_host_exit(19);
        return;
    }
    u32 old_draw = draw;
    GFX2_ModeInfo mode;
    struct native_screen occupied = {0};
    if (gfx_enter_for(APP_ID_MIN, 1, &child_a, &gen) ||
        gfx2_screen_surface(child_a, 0, GFX2_ROLE_DRAW, &draw) || draw == old_draw ||
        gfx2_surface_desc(old_draw, &(GFX2_SurfaceDesc){0}) != OS32_ERR_STALE ||
        gfx2_active()->head[0].binding.screen.ctx != vram + CIRRUS_DRAW_OFF ||
        gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 0, &mode) ||
        cirrus_native_ops.bind_screen(&cirrus_display, 0, &mode, &occupied) != OS32_ERR_NOSPC)
        pc98_host_exit(19);
    u32 child_colors[256];
    if (dac_writes != 768 || releases != 1 || gfx2_palette_get(a, 0, 256, child_colors) ||
        memcmp(defaults, child_colors, sizeof(child_colors))) pc98_host_exit(19);
    for (unsigned i = 0; i < 256; ++i) {
        u32 effective = 0;
        for (unsigned c = 0; c < 3; ++c)
            effective = (effective << 8) | ((colors[i][c]*255u+31)/63);
        if (effective != defaults[i]) pc98_host_exit(19);
    }
    check_zero(vram, 19);
    check_zero(vram + CIRRUS_CLIENT_OFF, 19);
    check_zero(vram + CIRRUS_DRAW_OFF, 19);
    if (gfx2_palette(child_a, 20, 1, &white)) pc98_host_exit(19);
    if (paint) {
        u8 child_pixels[RW*RH];
        kmemset(child_pixels, 0x59, sizeof(child_pixels));
        if (gfx2_screen_surface(child_a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(19);
        put_area(child_a, gen, draw, child_pixels, 19);
    }
    if (gfx_leave_for(APP_ID_MIN, child_a) ||
        gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) != 1) pc98_host_exit(19);
    appslot_gfx_owner_exit(APP_ID_MIN);
    appslot_switch_to(APP_ID_SHELL);
    check_colors(a);
    check_legacy(a);
    if (paint) {
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(19);
        put_area(a, gfx2_active()->gen, draw, pixels, 19);
        check_area(a, gfx2_active()->gen, draw, pixels, 19);
        if (memcmp(saved_vis, vram, sizeof(saved_vis))) pc98_host_exit(19);
        present_clean(a, 19);
    }
}

static const GfxBackendV2 *mode_backend;
static unsigned mode_calls, bind_calls;

static int count_mode(void *ctx, u32 head, u32 mask, const GFX2_ModeInfo *mode,
                      const struct gfx2_surf *surf)
{
    ++mode_calls;
    return mode_backend->mode_set(ctx, head, mask, mode, surf);
}

static int count_bind(void *provider, u32 head, const GFX2_ModeInfo *mode,
                      struct native_screen *out)
{
    ++bind_calls;
    return cirrus_native_ops.bind_screen(provider, head, mode, out);
}

static void check_fixed_mode(u32 a, u32 display, u32 raw, u32 draw)
{
    struct gfx2_adapter *adapter = gfx2_active();
    const struct native_ops *native = adapter->v1->native_ops;
    mode_backend = adapter->be;
    GfxBackendV2 counted_mode = *mode_backend;
    struct native_ops counted_native = *native;
    counted_mode.mode_set = count_mode;
    counted_native.bind_screen = count_bind;
    adapter->be = &counted_mode;
    adapter->v1->native_ops = &counted_native;

    unsigned before = starts;
    u8 *dirty = adapter->head[0].binding.dirty;
    static u8 saved_dirty[DIRTY_BYTES];
    kmemcpy(saved_dirty, dirty, sizeof(saved_dirty));
    int rc = gfx2_mode_set(a, 0, 1, 1, display);
    int bad_sid_rc = gfx2_mode_set(a, 0, 1, 1, draw);
    adapter->be = mode_backend;
    adapter->v1->native_ops = native;

    u32 current;
    if (rc || bad_sid_rc != OS32_ERR_INVAL || mode_calls || bind_calls || starts != before ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &current) || current != draw ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &current) || current != display ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &current) || current != raw ||
        adapter->head[0].binding.dirty != dirty || memcmp(saved_dirty, dirty, sizeof(saved_dirty)))
        pc98_host_exit(10);
}

void _start(void)
{
    pc98_base_init();
    wab_glue_xe10.probe = cirrus_identify;
    wab_glue_xe10.in = chip_in;
    wab_glue_xe10.out = chip_out;
    wab_glue_xe10.lin_base = (u32)vram;
    wab_glue_xe10.lin_size = sizeof(vram);
    static CirrusModuleContext context = {&gfx_backend_cirrus, &gfx_counters,
        &gfx_current_height, &gfx_flip_enabled, &gfx_display_page};
    if (cirrus_module_init(&gfx_backend_cirrus, &context)) pc98_host_exit(1);
    struct ledger_surface *bb = &ledger_surfaces[5];
    *bb = ledger_surfaces[0];
    bb->backend = LEDGER_SF_CIRRUS; bb->first = ((u32)vram+CIRRUS_CLIENT_OFF)/PAGE_SIZE;
    bb->npages = CIRRUS_SURFACE_SIZE/PAGE_SIZE; bb->backing = LEDGER_SB_MMIO;
    bb->width = bb->pitch = CIRRUS_PITCH; bb->height = CIRRUS_HEIGHT;
    bb->planes = 1; bb->format = GFX_BB_PACKED8;
    bb->cache = LEDGER_CACHE_UC;
    ledger_surfaces[6] = *bb;
    ledger_surfaces[6].first = (u32)vram/PAGE_SIZE;
    ledger_surfaces[6].owner = LEDGER_OWNER_KERNEL;
    ledger_surfaces[6].role = LEDGER_ROLE_DISPLAY;
    gfx_set_backend_pref(LEDGER_SF_CIRRUS);
    u32 a, gen, draw, display, current;
    if (CIRRUS_CASE == 5) {
        gfx_init();
        check_route(2, 1, 1); /* FF82h → enter (03h=2)、切替は一度 */
        unsigned before = starts;
        appslot_gfx_access(0); /* 閉じたアクセスから復帰し、同一モードの早期 return を通らない。 */
        gfx_init();
        if (starts != before + 2) pc98_host_exit(21);
        check_route(2, 1, 1);
        gfx_backend_cirrus.leave();
        check_route(3, 2, 0);
        gfx_backend_cirrus.enter();
        check_route(4, 3, 1);
        gfx_shutdown();
        check_route(5, 4, 0);
        pc98_host_exit(0);
    }
    if (CIRRUS_CASE == 6) {
        /* 登録枠を埋め、init 後、enter 前の Cirrus 用の枠確保を失敗させる。 */
        static struct gfx_provider providers[GFX2_MAX_ADAPTERS];
        for (unsigned i = 0; i < GFX2_MAX_ADAPTERS; i++) {
            providers[i] = *display_provider_for(&gfx_backend_pc98);
            if (gfx2_adapter_register(&providers[i], 0)) pc98_host_exit(1);
        }
        gfx_init();
        if (gfx_is_started() || devres_current())
            pc98_host_exit(21);
        check_route(2, 2, 0); /* FF82h → 03h=0 */
        pc98_host_exit(0);
    }
    gui = 1;
    appslot_gui_registration(1);
    if (gfx_enter_for(owner, 1, &a, &gen) || gfx2_active()->v1 != &gfx_backend_cirrus ||
        gfx2_active()->head[0].binding.alias)
        pc98_host_exit(1);
    u32 pal[256];
    if (gfx2_palette_get(a, 0, 256, pal)) pc98_host_exit(7);
    for (unsigned i = 0; i < 256; ++i) {
        u32 expected = 0;
        for (unsigned c = 0; c < 3; ++c) expected = expected << 8 | (colors[i][c]*255+31)/63;
        if (pal[i] != expected) pc98_host_exit(7);
    }
    palette_cases(a);
    if (CIRRUS_CASE >= 3) {
        parent_roundtrip(a, gen, pal);
        pc98_host_exit(0);
    }
    GFX2_Caps caps;
    GFX2_ConnectorInfo conn;
    static u16 gamma[3*256];
    u32 seen = 1234;
    if (gfx2_caps(a, &caps, sizeof(caps)) || caps.heads != 1 || caps.connectors != 1 ||
        caps.palette_entries != 256 || caps.gamma_bits || caps.vblank_irq || caps.flip_vblank ||
        gfx2_connector_info(a, 0, &conn) || conn.edid_blocks || conn.status != GFX2_CONN_ON ||
        gfx2_gamma(a, 0, gamma) != OS32_ERR_NOSYS || gfx2_dpms(a, 0, 0) != OS32_ERR_NOSYS ||
        gfx2_vblank_wait(a, 0, 0, 1, &seen) != OS32_ERR_NOSYS || seen != 1234)
        pc98_host_exit(10);
    GFX2_ModeInfo m;
    u8 edid[128];
    kmemset(edid, 0xa7, sizeof(edid));
    if (gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 0, &m) || m.id != 1 || m.reserved ||
        gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 1, &m) != OS32_ERR_INVAL ||
        gfx2_mode_get(a, 0, 0, 0, &m) != OS32_ERR_INVAL ||
        gfx2_connector_edid(a, 0, 0, edid) != OS32_ERR_NOSYS ||
        gfx2_connector_edid(a, 0, 1, edid) != OS32_ERR_INVAL) pc98_host_exit(10);
    for (unsigned i = 0; i < sizeof(edid); ++i) if (edid[i] != 0xa7) pc98_host_exit(10);
    u32 raw, pitch;
    void *va;
    GFX2_SurfaceDesc raw_desc;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &raw)) pc98_host_exit(2);
    kmemset(vram + CIRRUS_CLIENT_OFF, 0xa7, CIRRUS_SURFACE_SIZE);
    gfx_backend_cirrus.present_rect(0, 0, CIRRUS_WIDTH, CIRRUS_HEIGHT);
    kmemcpy(saved_vis, vram, sizeof(saved_vis));
    wab_glue_xe10.lin_size = CIRRUS_DRAW_OFF;
    draw = ~0u;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) != OS32_ERR_NOSPC ||
        draw != ~0u || gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &current) ||
        current != raw || gfx2_surface_desc(raw, &raw_desc) ||
        memcmp(saved_vis, vram, sizeof(saved_vis))) pc98_host_exit(2);
    wab_glue_xe10.lin_size = sizeof(vram);
    kmemset(vram + CIRRUS_DRAW_OFF, 0x59, CIRRUS_SURFACE_SIZE);
    unsigned before = starts;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) || starts != before ||
        memcmp(saved_vis, vram, sizeof(saved_vis))) pc98_host_exit(2);
    {
        struct gfx2_adapter *adapter = gfx2_active();
        void *ctx = adapter->head[0].binding.screen.ctx;
        int y = CIRRUS_HEIGHT - 1, x = CIRRUS_WIDTH - 1;
        u8 *last = vram + y * CIRRUS_PITCH;
        u8 span[] = {17, 23, 42};
        u8 prior[2048];
        kmemcpy(prior, last, x + 1);
        kmemset(last, 0x55, x + 1);
        if (adapter->v1->native_ops->front_row(ctx, 3, y, 3, span) ||
            adapter->v1->native_ops->front_row(ctx, x, y, 1, span + 2))
            pc98_host_exit(2);
        for (int i = 0; i <= x; ++i)
            if (last[i] != (i == x ? 42 : i >= 3 && i < 6 ? span[i-3] : 0x55))
                pc98_host_exit(2);
        kmemcpy(last, prior, x + 1);
    }
    check_zero(vram + CIRRUS_DRAW_OFF, 2);
    present_clean(a, 2);
    if (gfx2_lock(raw, 0, &va, &pitch) != OS32_ERR_INVAL ||
        gfx2_lock(display, 0, &va, &pitch) != OS32_ERR_INVAL ||
        gfx2_flip(a, 0, draw, 0, 1) != OS32_ERR_INVAL) pc98_host_exit(10);
    const u32 lock_flags[] = {GFX2_LOCK_READONLY, 0, GFX2_LOCK_DISCARD};
    struct gfx2_surf *alias = gfx2_active()->head[0].binding.alias;
    for (unsigned i = 0; i < sizeof(lock_flags)/sizeof(lock_flags[0]); ++i) {
        if (gfx2_lock(draw, lock_flags[i], &va, &pitch) != OS32_ERR_NOSYS ||
            alias->state != GFX2_ST_IDLE) pc98_host_exit(10);
    }
    check_zero(vram + CIRRUS_DRAW_OFF, 10);
    u8 pixels[2][4] = {{1,2,0,0}, {3,4,0,0}}, got[2][4] = {{0}};
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA,.dst=draw,.dx=3,.dy=1,.dw=2,.dh=2,.pitch=4,.data=(u32)pixels};
    GFX2_Op get = {.op=GFX2_OP_READBACK,.src=draw,.sx=3,.sy=1,.sw=2,.sh=2,.pitch=4,.data=(u32)got};
    submit(a, gen, get, 2);
    if (got[0][0] || got[1][1] || vram[CIRRUS_PITCH+3] != 0xa7) pc98_host_exit(2);
    submit(a, gen, put, 4);
    put.dx = 13;
    submit(a, gen, put, 4);
    if (!mode_entry(a, display, 0)) pc98_host_exit(10);
    check_fixed_mode(a, display, raw, draw);
    if (reevaluations) pc98_host_exit(10);
    struct layer_head *layers = gfx2_active()->head[0].binding.layers;
    layers->current[1] = (struct layer_candidate){.visible=1, .how=GFX2_HOW_SW,
        .x=3, .y=1, .w=1, .h=1, .box={3,1,1,1}, .cursor={.pfn=V2P(pages)/PAGE_SIZE+next_page}};
    if (next_page >= sizeof(pages)/PAGE_SIZE) pc98_host_exit(3);
    kmemset(pages + next_page*PAGE_SIZE, 0, 4);
    if (gfx2_present_draw(a, 0, 3, 1, 2, 2)) pc98_host_exit(4);
    layers->current[1] = (struct layer_candidate){0};
    if (!exchange_row(a,display,3,1,vram+CIRRUS_PITCH,packed_pixel,1,2)) pc98_host_exit(39);
    if (!white_overlay(layers,3,1,vram+CIRRUS_PITCH+3)) pc98_host_exit(4);
    for (unsigned i = 0; i < CIRRUS_SURFACE_SIZE; ++i) {
        unsigned x = i % CIRRUS_PITCH, y = i / CIRRUS_PITCH;
        u8 expected = x >= 3 && x < 5 && y >= 1 && y < 3 ? pixels[y-1][x-3] : 0xa7;
        if (vram[i] != expected || vram[CIRRUS_CLIENT_OFF+i] != 0xa7) pc98_host_exit(4);
    }
    get.sx = 13;
    submit(a, gen, get, 4);
    if (memcmp(got, pixels, sizeof(got))) pc98_host_exit(4);
    gfx_backend_cirrus.present_rect(13, 1, 2, 2);
    if (vram[2*CIRRUS_PITCH+14] != 0xa7) pc98_host_exit(4);
    if (gfx2_present_draw(a, 0, 13, 1, 2, 2) || vram[2*CIRRUS_PITCH+14] != 4 ||
        vram[2*CIRRUS_PITCH+15] != 0xa7) pc98_host_exit(4);
    window_and_copy(a, gen);
    sparse(a, gen, draw, 0);
    sparse(a, gen, draw, 1);
    copy_area(a, gen, draw);
    before = starts;
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_FILL,.dst=draw,.dx=22,.dy=1,.dw=3,.dh=2,
           .fg={17,0},.rop=GFX2_ROP_PATCOPY}, 5);
    if (starts != before + 1) pc98_host_exit(5);
    before = starts;
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_COPY,.src=draw,.dst=draw,.sx=22,.sy=1,.dx=23,
           .dy=2,.sw=3,.sh=2,.dw=3,.dh=2,.rop=GFX2_ROP_SRCCOPY}, 5);
    if (starts != before + 1 || gfx2_present_draw(a, 0, 25, 3, 1, 1) ||
        vram[3*CIRRUS_PITCH+25] != 17) pc98_host_exit(5);
    submit(a, gen, put, 9);
    const unsigned dirty_byte = CIRRUS_PITCH / 8 + 13 / 8;
    const unsigned dirty_mask = 0x80u >> (13 % 8);
    busy_after = starts + 1;
    if (gfx2_present_draw(a, 0, 13, 1, 1, 1) != OS32_ERR_IO ||
        gfx2_active()->state != GFX2_AD_LOST ||
        !(gfx2_active()->head[0].binding.dirty[dirty_byte] & dirty_mask) ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &current) != OS32_ERR_STALE ||
        gfx2_surface_desc(draw, &(GFX2_SurfaceDesc){0}) != OS32_ERR_STALE)
        pc98_host_exit(9);
    static u8 saved[sizeof(vram)];
    kmemcpy(saved, vram, sizeof(vram));
    if (gfx2_mode_set(a, 0, 1, 1, display) != OS32_ERR_NOSPC ||
        memcmp(saved, vram, sizeof(vram)) || gfx2_active()->state != GFX2_AD_LOST)
        pc98_host_exit(8);
    before = starts;
    if (CIRRUS_CASE == 1) busy_after = starts + 2;
    if (CIRRUS_CASE == 2) busy_after = 0;
    if (gfx_leave_for(owner, a)) pc98_host_exit(8);
    int restart = gfx_enter_for(owner, 1, &a, &gen);
    if (CIRRUS_CASE < 2) {
        /* 初期化の失敗は、標準の画面で開き直して成功を返す。 */
        if (restart || gfx2_active()->v1 != &gfx_backend_pc98 || !gfx_is_started() ||
            display_provider_preference() != LEDGER_SF_PC98 || gfx_backend_cirrus.probe() || relay_on ||
            starts != before + 2 * CIRRUS_CASE ||
            memcmp(vram + CIRRUS_CLIENT_OFF, saved + CIRRUS_CLIENT_OFF, CIRRUS_SURFACE_SIZE) ||
            memcmp(vram + CIRRUS_DRAW_OFF, saved + CIRRUS_DRAW_OFF, CIRRUS_SURFACE_SIZE))
            pc98_host_exit(20);
        if (!CIRRUS_CASE && memcmp(vram, saved, CIRRUS_SURFACE_SIZE)) pc98_host_exit(20);
        if (CIRRUS_CASE) check_zero(vram, 20);
    } else {
        GFX2_SurfaceDesc desc;
        if (restart || gfx2_active()->v1 != &gfx_backend_cirrus || starts != before + 2 ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) || gfx2_surface_desc(draw, &desc) ||
            desc.pool != GFX2_POOL_VRAM || desc.gpu_off != CIRRUS_DRAW_OFF) pc98_host_exit(8);
        check_zero(vram, 8);
        check_zero(vram + CIRRUS_CLIENT_OFF, 8);
        check_zero(vram + CIRRUS_DRAW_OFF, 8);
    }
    pc98_host_exit(0);
}
