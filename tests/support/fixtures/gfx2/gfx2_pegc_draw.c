#include "lib/gfx2_pixel.h"
#include "overlay_row.h"
#include "layer_private.h"
#define GFX2_PC98_DEFINE_BASE
#include "gfx2_pc98_base.inc"
#include "sys/hal/gfx/sync/sync_int.h"
#include "pegc_kind.h"
#include "pc98_video.h"

void pegc_host_setup(void);
void pegc_host_drop_sync(void);
int pegc_host_bind_sync(void);
u8 *pegc_host_front(void);
int pegc_host_dac(u32 index, u32 color);
volatile u32 tick_count;
int serial_gate_active(void) { return 0; }
u32 cpu_loops_per_tick(void) { return 0; }
int gfxsync_cfg_lookup(const char *key, struct gfxsync_cfg *out) { return OS32_ERR_NOTFOUND; }
int ledger_surface_release(u32 id) { ledger_surfaces[id].npages = 0; return 1; }
int ledger_surface_create(const struct ledger_surface *surface, u32 *id)
{
    ledger_surfaces[1] = *surface;
    if (id) *id = 1;
    return 1;
}

static unsigned sync_writes;
int __real_gfxsync_write_rows(GfxSyncCtx *, u32, u32, u32, u32, const u8 *, u32);
int __wrap_gfxsync_write_rows(GfxSyncCtx *ctx, u32 x, u32 y, u32 w, u32 h,
                              const u8 *src, u32 pitch)
{
    ++sync_writes;
    return __real_gfxsync_write_rows(ctx, x, y, w, h, src, pitch);
}

static void present_clean(u32 a, int error)
{
    unsigned before = sync_writes;
    if (gfx2_present_draw(a, 0, 0, 0, PEGC_WIDTH, PEGC_HEIGHT_480) ||
        before != sync_writes) pc98_host_exit(error);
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
    if (gfx2_present_draw(a, 0, 0, 0, PEGC_WIDTH, PEGC_HEIGHT_480)) pc98_host_exit(error);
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
    u8 *front = pegc_host_front() + RY*PEGC_PITCH + RX;
    for (unsigned i = 0; i < sizeof(expected); ++i) expected[i] = 100+i;
    if (keyed) expected[written[0]] = 9;
    put_area(a, gen, draw, expected, error);
    for (int y = 0; y < RH; ++y)
        if (memcmp(front+y*PEGC_PITCH, expected+y*RW, RW)) pc98_host_exit(error);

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
    gfx_backend_pegc.present_rect(RX, RY, RW, RH);
    kmemset(visible, 0xa7, sizeof(visible));
    for (int y = 0; y < RH; ++y)
        if (memcmp(front+y*PEGC_PITCH, visible+y*RW, RW)) pc98_host_exit(error);
    if (gfx2_present_draw(a, 0, RX+x0, RY+y0, 2, 2)) pc98_host_exit(error);
    visible[written[0]] = visible[written[1]] = value;
    for (int y = 0; y < RH; ++y)
        if (memcmp(front+y*PEGC_PITCH, visible+y*RW, RW)) pc98_host_exit(error);
    if (gfx2_present_draw(a, 0, 0, 0, PEGC_WIDTH, PEGC_HEIGHT_480)) pc98_host_exit(error);
    visible[written[2]] = visible[written[3]] = value;
    for (int y = 0; y < RH; ++y)
        if (memcmp(front+y*PEGC_PITCH, visible+y*RW, RW)) pc98_host_exit(error);
    present_clean(a, error);
    for (unsigned i = 0; i < sizeof(written); ++i) expected[written[i]] = value;
    check_area(a, gen, draw, expected, error);
    if (keyed) {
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
    if (gfx2_present_draw(a, 0, 0, 0, PEGC_WIDTH, PEGC_HEIGHT_480) ||
        gfx2_surface_create(a, COPY_W, COPY_H, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &sid))
        pc98_host_exit(18);
    kmemset(sentinel, GUARD, sizeof(sentinel));
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=sid, .dw=COPY_W, .dh=COPY_H,
           .data=(u32)sentinel, .pitch=COPY_W}, 18);
    unsigned before = sync_writes;
    submit(a, gen, (GFX2_Op){.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY, .src=draw, .dst=sid,
           .sx=RX+1, .sy=RY, .dw=COPY_W, .dh=COPY_H, .sw=COPY_W, .sh=COPY_H}, 18);
    if (sync_writes != before) pc98_host_exit(18);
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

static void transfer(u32 a, u32 gen, u32 draw, int read, int x, u8 *buffer)
{
    GFX2_Op op = {.pitch = 5, .data = (u32)buffer};
    if (read) {
        op.op = GFX2_OP_READBACK;
        op.src = draw;
        op.sx = x; op.sy = 3; op.sw = 2; op.sh = 2;
    } else {
        op.op = GFX2_OP_HOSTDATA;
        op.dst = draw;
        op.dx = x; op.dy = 3; op.dw = 2; op.dh = 2;
    }
    u32 done, fence;
    if (gfx2_submit(a, &op, 1, gen, &done, &fence) || done != 1 || fence) pc98_host_exit(5);
}

void _start(void)
{
    u32 a, gen, draw = ~0u;
    pc98_base_init();
    pegc_host_setup();
    struct ledger_surface *bb = &ledger_surfaces[0], *scan = &ledger_surfaces[1];
    bb->backend = LEDGER_SF_PEGC; bb->pitch = PEGC_PITCH; bb->height = PEGC_HEIGHT_480;
    bb->planes = 1; bb->format = GFX_BB_PACKED8;
    *scan = *bb;
    scan->role = LEDGER_ROLE_DISPLAY; scan->backing = LEDGER_SB_VRAM;
    scan->first = PEGC_LINEAR_BASE / PAGE_SIZE;
    gfx_set_backend_pref(GFX_PREF_PEGC);
    if (gfx_enter_for(owner, 1, &a, &gen) || gfx2_active()->v1 != &gfx_backend_pegc ||
        page_allocs) pc98_host_exit(1);
    GFX2_ModeInfo m;
    GFX2_HeadInfo head;
    GFX2_ConnectorInfo conn;
    GFX2_Caps caps;
    u32 seen = 0x1234, display;
    static u16 gamma[3 * 256];
    if (gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 0, &m) || m.id != 1 || m.reserved ||
        gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 1, &m) != OS32_ERR_INVAL ||
        gfx2_mode_get(a, 0, 0, 0, &m) != OS32_ERR_INVAL ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
        gfx2_head_info(a, 0, &head) || head.mode_id != 1 || head.scanout_sid != display ||
        gfx2_connector_info(a, 0, &conn) || conn.edid_blocks || conn.status != GFX2_CONN_ON ||
        gfx2_caps(a, &caps, sizeof(caps)) || caps.heads != 1 || caps.connectors != 1 ||
        caps.gamma_bits || caps.vblank_irq || caps.flip_vblank || caps.palette_entries != 256 ||
        gfx2_gamma(a, 0, gamma) != OS32_ERR_NOSYS ||
        gfx2_dpms(a, 0, 0) != OS32_ERR_NOSYS ||
        gfx2_vblank_wait(a, 0, 0, 1, &seen) != OS32_ERR_NOSYS || seen != 0x1234 ||
        gfx2_flip(a, 0, display, 0, 1) != OS32_ERR_INVAL) pc98_host_exit(10);
    u8 edid[128];
    kmemset(edid, 0xa7, sizeof(edid));
    if (gfx2_connector_edid(a, 0, 1, edid) != OS32_ERR_INVAL ||
        gfx2_connector_edid(a, 0, 0, edid) != OS32_ERR_NOSYS)
        pc98_host_exit(12);
    for (u32 i = 0; i < sizeof(edid); ++i)
        if (edid[i] != 0xa7) pc98_host_exit(12);
    u8 *front = pegc_host_front();
    kmemset(client, 0xa7, sizeof(client));
    gfx_backend_pegc.present_rect(0, 0, PEGC_WIDTH, PEGC_HEIGHT_480);
    kmemset(pages, 0xe5, sizeof(pages));
    fail_page_alloc = page_allocs + 1;
    GFX2_SurfaceDesc desc;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) != OS32_ERR_NOSPC ||
        draw != ~0u || gfx2_surface_desc(display, &desc)) pc98_host_exit(2);
    for (u32 i = 0; i < sizeof(client); ++i)
        if (front[i] != 0xa7) pc98_host_exit(2);
    unsigned before = sync_writes;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) ||
        sync_writes != before) pc98_host_exit(2);
    present_clean(a, 2);
    u8 data[7] = {1, 2, 0, 0, 0, 3, 4}, read[7] = {0};
    transfer(a, gen, draw, 1, 7, read);
    if (read[0] || read[1] || read[5] || read[6]) pc98_host_exit(2);
    for (u32 i = 0; i < sizeof(client); ++i)
        if (front[i] != 0xa7) pc98_host_exit(2);
    {
        struct gfx2_adapter *adapter = gfx2_active();
        void *ctx = adapter->head[0].binding.screen.ctx;
        int y = PEGC_HEIGHT_480 - 1, x = PEGC_WIDTH - 1;
        u8 *last = front + y * PEGC_PITCH;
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
    struct layer_head *layers = gfx2_active()->head[0].binding.layers;
    layers->current[1] = (struct layer_candidate){.visible=1, .how=GFX2_HOW_SW,
        .x=5, .y=2, .w=1, .h=1, .box={5,2,1,1}, .cursor={.pfn=V2P(pages)/PAGE_SIZE+next_page}};
    if (next_page >= sizeof(pages)/PAGE_SIZE) pc98_host_exit(3);
    kmemset(pages + next_page*PAGE_SIZE, 0, 4);
    u8 pixel = 91;
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA, .dst=draw, .dx=5, .dy=2,
                   .dw=1, .dh=1, .data=(u32)&pixel, .pitch=1};
    u32 done, fence;
    if (gfx2_submit(a, &put, 1, gen, &done, &fence) || done != 1 || fence ||
        gfx2_present_draw(a, 0, 5, 2, 1, 1) || front[2*PEGC_PITCH+5] != pixel)
        pc98_host_exit(2);
    layers->current[1] = (struct layer_candidate){0};
    if (!white_overlay(layers,5,2,front+2*PEGC_PITCH+5)) pc98_host_exit(2);
    u8 *confirmed = P2V(layers->base.pfn << 12);
    if (confirmed[2*layers->base_pitch+5] != pixel) pc98_host_exit(3);
    transfer(a, gen, draw, 0, 7, data);
    transfer(a, gen, draw, 0, 19, data);
    if (!mode_entry(a, display, 0)) pc98_host_exit(11);
    u32 current, pitch;
    void *va;
    u32 raw;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_CLIENT, &raw) ||
        gfx2_lock(raw, 0, &va, &pitch) != OS32_ERR_INVAL ||
        gfx2_lock(display, 0, &va, &pitch) != OS32_ERR_INVAL ||
        gfx2_mode_set(a, 0, 1, 1, display) || reevaluations ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &current) || current != draw ||
        gfx2_mode_set(a, 0, 1, 1, draw) != OS32_ERR_INVAL ||
        gfx2_flip(a, 0, draw, 0, 1) != OS32_ERR_INVAL ||
        gfx2_lock(draw, 0, &va, &pitch) != OS32_ERR_NOSYS) pc98_host_exit(11);
    gfx_backend_pegc.present_rect(19, 3, 2, 2);
    if (gfx2_present_draw(a, 0, 7, 3, 2, 2)) pc98_host_exit(6);
    for (u32 i = 0; i < sizeof(client); ++i) {
        u32 x = i % PEGC_PITCH, y = i / PEGC_PITCH;
        u8 expected = (x >= 7 && x < 9 && y >= 3 && y < 5) ? data[(y-3)*5+x-7] : 0xa7;
        if (x == 5 && y == 2) expected = pixel;
        if (front[i] != expected || client[i] != 0xa7) pc98_host_exit(6);
    }
    transfer(a, gen, draw, 1, 19, read);
    if (memcmp(read, data, sizeof(read))) pc98_host_exit(6);
    pegc_host_drop_sync();
    if (gfx2_present_draw(a, 0, 19, 3, 2, 2) != OS32_ERR_NOSYS ||
        gfx2_active()->state != GFX2_AD_OK || gfx2_active()->gen != gen ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &current) || current != draw) pc98_host_exit(7);
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            if (front[(3+y)*PEGC_PITCH+19+x] != 0xa7) pc98_host_exit(7);
    if (pegc_host_bind_sync() ||
        gfx2_present_draw(a, 0, 19, 3, 2, 2)) pc98_host_exit(7);
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            if (front[(3+y)*PEGC_PITCH+19+x] != data[y*5+x]) pc98_host_exit(7);
    present_clean(a, 7);
    GFX2_Op fill = {.op=GFX2_OP_FILL, .dst=display, .dw=1, .dh=1,
                    .fg.v=0x57, .rop=GFX2_ROP_PATCOPY};
    u8 old_base = confirmed[0];
    if (gfx2_submit(a, &fill, 1, gen, &done, &fence) || done != 1 ||
        client[0] != 0x57 || front[0] != 0xa7 || confirmed[0] != old_base ||
        gfx2_present(a, 0, 0, 0, 1, 1) || front[0] != 0x57 || confirmed[0] != 0x57)
        pc98_host_exit(19);
    u32 colors[256];
    if (gfx2_palette_get(a, 0, 256, colors)) pc98_host_exit(13);
    for (u32 i = 0; i < 256; ++i)
        if (!pegc_host_dac(i, colors[i])) pc98_host_exit(13);
    for (u32 i = 0; i < 16; ++i)
        if (colors[i] != gfx2_px_default_color(i)) pc98_host_exit(13);
    u32 index = 16;
    for (u32 r = 0; r <= 255; r += 51)
        for (u32 g = 0; g <= 255; g += 51)
            for (u32 b = 0; b <= 255; b += 51)
                if (colors[index++] != ((r << 16) | (g << 8) | b)) pc98_host_exit(13);
    for (u32 v = 8; v <= 238; v += 10)
        if (colors[index++] != v * 0x010101u) pc98_host_exit(13);
    if (gfx2_palette_get(a, 0, 0, NULL) != 256) pc98_host_exit(8);
    const u8 values[] = {0, 1, 127, 128, 254, 255};
    for (u32 i = 0; i < sizeof(values); ++i) {
        u32 color = (values[i] << 16) | (values[(i+1)%6] << 8) | values[(i+2)%6], actual;
        if (gfx2_palette(a, 32+i, 1, &color) || !pegc_host_dac(32+i, color) ||
            gfx2_palette_get(a, 32+i, 1, &actual) || actual != color) pc98_host_exit(8);
    }
    if (!exchange_row(a,display,7,3,front+3*PEGC_PITCH,packed_pixel,data[0],data[1])) pc98_host_exit(39);
    u32 sid;
    u8 window_data[6] = {1, 2, 3, 4, 5, 255};
    if (gfx2_surface_create(a, 3, 2, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &sid) || gfx2_surface_desc(sid, &desc))
        pc98_host_exit(14);
    put = (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=sid, .dw=3, .dh=2,
                    .data=(u32)window_data, .pitch=3};
    if (gfx2_submit(a, &put, 1, gen, &done, &fence) || done != 1 ||
        gfx2_bind_window(1, a, gen, sid, desc.gen, 3, 2) ||
        gfx2_copy_window(1, (GXRect){1, 0, 2, 2}, 31, 7) ||
        gfx2_present_draw(a, 0, 31, 7, 2, 2) ||
        front[7*PEGC_PITCH+30] != 0xa7 || front[7*PEGC_PITCH+31] != 2 ||
        front[7*PEGC_PITCH+32] != 3 || front[8*PEGC_PITCH+30] != 0xa7 ||
        front[8*PEGC_PITCH+31] != 5 || front[8*PEGC_PITCH+32] != window_data[5] ||
        gfx2_unbind_window(1) || gfx2_surface_free(sid)) pc98_host_exit(14);
    sparse(a, gen, draw, 0);
    sparse(a, gen, draw, 1);
    copy_area(a, gen, draw);
    if (gfx_backend_pegc.child_defaults()) pc98_host_exit(13);
    for (u32 i = 0; i < sizeof(client); ++i)
        if (client[i] || front[i]) pc98_host_exit(13);
    u32 reset[256];
    if (gfx2_palette_get(a, 0, 256, reset) || memcmp(reset, colors, sizeof(colors)))
        pc98_host_exit(13);
    for (u32 i = 0; i < 256; ++i)
        if (!pegc_host_dac(i, reset[i])) pc98_host_exit(13);
    unsigned frees = page_frees;
    if (gfx_leave_for(owner, a) || page_frees != frees + 4 /* DRAW, B, dirty, hidden cursor */) pc98_host_exit(9);
    pc98_host_exit(0);
}
