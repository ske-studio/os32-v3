#include "overlay_row.h"
#define GFX2_PC98_DEFINE_BASE
#include "gfx2_pc98_base.inc"
#include "extended.h"
#include "gfx2_sw.h"
#include "../fail.h"
#include "layer_private.h"
#include "display_provider.h"
#include "gfx_osri.h"
#include "gfx_osri_view.h"
#include "pcm_contract.h"

volatile u32 tick_count;
static unsigned loads, shows;
int input_peekkey(void) { __builtin_trap(); }
int input_trygetkey(void) { __builtin_trap(); }
int input_trygetrawkey(void) { __builtin_trap(); }
void idle_wait_step(void) { __builtin_trap(); }

int serial_gate_active(void) { return 0; }
int serialfs_is_mounted(void) { return 0; }
int snd2_pcm_busy(void) { return 0; }
int pcm_state(void) { return PCM_ST_CLOSED; }

int osri_load_checked(const char *path, struct gfx_kernel_fb *dst, struct OsriImage *image)
{
    ++loads;
    for (unsigned p=0; p<4; ++p) dst->planes[p][GFX_PLANE_SZ-1] = 1;
    return 0;
}

int pc98_osri_show(const struct OsriImage *image, struct OsriViewRun *ctl)
{
    ++shows;
    return 0;
}

static void run_op(u32 adapter, u32 gen, GFX2_Op *op)
{
    u32 done, fence;
    if (gfx2_submit(adapter, op, 1, gen, &done, &fence) || done != 1 || fence)
        pc98_host_exit(5);
}

static void queries(u32 a, u32 gen, u32 draw, u32 src)
{
    GFX2_Op op = {.op=GFX2_OP_COPY, .src=src, .dst=draw, .sw=1, .sh=1,
                  .dw=1, .dh=1, .rop=GFX2_ROP_SRCCOPY};
    u32 how = ~0u, done = 9, fence = 9;
    struct gfx2_binding *b = &gfx2_active()->head[0].binding;
    static u8 initial[GFX_PLANE_SZ];
    /* INDEX8 18 maps to planar colour 1. Native self-COPY would read zero. */
    u8 index=18, result=0;
    u32 saved=gfx2_pal[index];
    gfx2_pal[index]=gfx2_pal[1];
    GFX2_Op put={.op=GFX2_OP_HOSTDATA,.dst=src,.dw=1,.dh=1,.pitch=1,.data=(uptr)&index};
    GFX2_Op get={.op=GFX2_OP_READBACK,.src=draw,.sw=1,.sh=1,.pitch=1,.data=(uptr)&result};
    run_op(a,gen,&put);
    kmemcpy(initial, b->dirty, sizeof(initial));
    if (gfx2_check_actual(a, gen, &op, &how) || how != GFX2_HOW_SW ||
        memcmp(initial, b->dirty, sizeof(initial)) ||
        gfx2_submit(a, &op, 1, gen, &done, &fence) || done != 1 || fence || !(b->dirty[0] & 0x80))
        pc98_host_exit(13);
    run_op(a,gen,&get);
    gfx2_pal[index]=saved;
    if (result!=1) pc98_host_exit(13);
    kmemcpy(initial, b->dirty, sizeof(initial));
    op = (GFX2_Op){.op=GFX2_OP_FILL, .dst=draw, .dw=1, .dh=1, .fg.v=16,
                   .rop=GFX2_ROP_PATCOPY};
    how = ~0u;
    if (gfx2_check_actual(a, gen, &op, &how) != OS32_ERR_INVAL || how != ~0u ||
        gfx2_check_actual(a, gen+1, &op, &how) != OS32_ERR_STALE || how != ~0u)
        pc98_host_exit(13);
    GFX2_Op inputs[] = {{.op=GFX2_OP_SET_PATTERN},
                       {.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=1, .dh=1, .pitch=1}};
    ring3_in_syscall = 1;
    for (unsigned i = 0; i < 2; ++i) {
        inputs[i].data = (u32)user_bad;
        how = ~0u;
        if (gfx2_check_actual(a, gen, &inputs[i], &how) != OS32_ERR_INVAL || how != ~0u)
            pc98_host_exit(14);
        inputs[i].data = (u32)user_ok;
        if (gfx2_check_actual(a, gen, &inputs[i], &how)) pc98_host_exit(14);
    }
    ring3_in_syscall = 0;
    GFX2_Op pattern[] = {{.op=GFX2_OP_SET_PATTERN,.data=(u32)user_ok},
                        {.op=GFX2_OP_FILL,.dst=src,.dw=1,.dh=1,
                         .rop=GFX2_ROP_PATCOPY,.flags=GFX2_F_PAT}};
    if (gfx2_check_actual(a,gen,&pattern[0],&how) ||
        gfx2_check_actual(a,gen,&pattern[1],&how) != OS32_ERR_INVAL ||
        gfx2_submit(a,pattern,2,gen,&done,&fence) || done != 2 || fence ||
        gfx2_check_actual(a,gen,&pattern[1],&how) != OS32_ERR_INVAL ||
        gfx2_check_actual(~0u,gen,&op,&how) != OS32_ERR_INVAL) pc98_host_exit(13);
    if (memcmp(initial, b->dirty, sizeof(initial))) pc98_host_exit(13);
}

static void rows_case(u32 a, u32 gen, u32 draw, unsigned h)
{
    static u8 image[4][GFX_PLANE_SZ];
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    for (unsigned p = 0; p < 4; ++p)
        kmemcpy(image[p], ctx->draw[p], GFX_BPL*h);
    const unsigned edges[] = {0, 7, 8, 639};
    for (unsigned y = 0; y < h; y += h-1)
        for (unsigned i = 0; i < 4; ++i)
            for (u8 value = 0; value < 16; ++value) {
                unsigned x = edges[i], off = y*GFX_BPL + x/8;
                u8 mask = 0x80 >> (x%8);
                GFX2_Op put = {.op=GFX2_OP_HOSTDATA, .dst=draw, .dx=x, .dy=y,
                               .dw=1, .dh=1, .pitch=1, .data=(u32)&value};
                run_op(a, gen, &put);
                for (unsigned p = 0; p < 4; ++p) {
                    image[p][off] = (image[p][off] & ~mask) | ((value >> p & 1) ? mask : 0);
                    if (image[p][off] != ctx->draw[p][off]) pc98_host_exit(6);
                }
                u8 actual = 0xff;
                GFX2_Op get = {.op=GFX2_OP_READBACK, .src=draw, .sx=x, .sy=y,
                               .sw=1, .sh=1, .pitch=1, .data=(u32)&actual};
                run_op(a, gen, &get);
                if (actual != value) pc98_host_exit(15);
            }
    u8 in[6] = {4, 5, 0xab, 8, 9, 0xcd}, out[6];
    kmemset(out, 0xaa, sizeof(out));
    GFX2_Op ops[] = {
        {.op=GFX2_OP_HOSTDATA, .dst=draw, .dx=7, .dy=8, .dw=2,.dh=2,.pitch=3,.data=(u32)in},
        {.op=GFX2_OP_READBACK, .src=draw, .sx=7, .sy=8, .sw=2,.sh=2,.pitch=3,.data=(u32)out}
    };
    run_op(a, gen, &ops[0]);
    for (unsigned p = 0; p < 4; ++p) {
        u8 *line = ctx->draw[p] + 9*GFX_BPL;
        if ((line[0] & 1) != ((8 >> p) & 1) ||
            (line[1] >> 7) != ((9 >> p) & 1)) pc98_host_exit(6);
    }
    run_op(a, gen, &ops[1]);
    if (memcmp(out, (u8[]){4,5,0xaa,8,9,0xaa}, 6)) pc98_host_exit(6);
}

static void check_batch(u32 a, u32 gen, u32 draw)
{
    u32 src, done, fence;
    if (gfx2_surface_create(a, 1, 1, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &src)) pc98_host_exit(10);
    queries(a, gen, draw, src);
    u8 value = 0x6d, shared = 0;
    GFX2_Op upload = {.op=GFX2_OP_HOSTDATA, .dst=src, .dw=1, .dh=1,
                      .pitch=1, .data=(u32)&value};
    run_op(a, gen, &upload);
    GFX2_Op ops[] = {
        {.op=GFX2_OP_READBACK, .src=src, .sw=1, .sh=1, .pitch=1, .data=(u32)&shared},
        {.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=1, .dh=1, .pitch=1, .data=(u32)&shared,
         .flags=GFX2_F_SRCKEY, .skey={13,13}}
    };
    GFX2_Op rejected[] = {
        {.op=GFX2_OP_FILL, .dst=draw, .dw=1, .dh=1, .fg.v=7, .rop=GFX2_ROP_PATCOPY},
        {.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=1, .dh=2, .pitch=1, .data=(u32)(u8[]){1,16}}
    };
    struct gfx2_binding *b = &gfx2_active()->head[0].binding;
    struct pc98_planar_ctx *c = b->screen.ctx;
    static u8 old_draw[4][GFX_PLANE_SZ], old_dirty[GFX_PLANE_SZ];
    static u8 old_banks[2][4][GVRAM_PLANE_SIZE];
    kmemcpy(old_banks, banks, sizeof(banks));
    kmemcpy(old_dirty, b->dirty, sizeof(old_dirty));
    for (unsigned p = 0; p < 4; ++p) kmemcpy(old_draw[p], c->draw[p], GFX_PLANE_SZ);
    done = fence = 9;
    if (gfx2_submit(a, rejected, 2, gen, &done, &fence) != OS32_ERR_INVAL || done || fence ||
        memcmp(old_dirty, b->dirty, sizeof(old_dirty)) || memcmp(old_banks, banks, sizeof(banks)))
        pc98_host_exit(10);
    for (unsigned p = 0; p < 4; ++p)
        if (memcmp(old_draw[p], c->draw[p], GFX_PLANE_SZ)) pc98_host_exit(10);
    if (gfx2_submit(a, ops, 2, gen, &done, &fence) || done != 2 || fence ||
        shared != value) pc98_host_exit(10);
    u8 actual = 0xff;
    GFX2_Op get = {.op=GFX2_OP_READBACK, .src=draw, .sw=1, .sh=1,
                   .pitch=1, .data=(u32)&actual};
    run_op(a, gen, &get);
    if (actual != 0x0d) pc98_host_exit(18);
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    for (unsigned p = 0; p < 4; ++p)
        if (ctx->draw[p][0] != ((13 >> p & 1) ? 0x80 : 0) ||
            banks[0][p][0] || banks[1][p][0]) pc98_host_exit(10);
    if (gfx2_active()->head[0].binding.dirty[0] != 0x80 || gfx2_surface_free(src))
        pc98_host_exit(10);
}

static unsigned plane_pixel(void *unused, int x)
{
    unsigned index = 0;
    for (int p=0; p<4; ++p)
        if (banks[dp][p][2*GFX_BPL] & (0x80 >> x)) index |= 1u << p;
    return index;
}

static void check_sparse(u32 a, u32 gen, u32 draw)
{
    u8 mask = 0x66;
    GFX2_Op mono = {.op=GFX2_OP_MONO, .dst=draw, .dy=2, .dw=8, .dh=1,
                    .fg.v=3, .bg.x=GFX2_CX_TRANSPARENT, .data=(u32)&mask, .pitch=1};
    run_op(a, gen, &mono);
    struct gfx2_binding *binding = &gfx2_active()->head[0].binding;
    struct pc98_planar_ctx *ctx = binding->screen.ctx;
    unsigned off = 2 * GFX_BPL;
    appslot_switch_to(APP_ID_MIN);
    if (gfx2_present_draw(a, 0, 1, 2, 2, 1) != OS32_ERR_BUSY || banks[dp][0][off])
        pc98_host_exit(19);
    appslot_switch_to(APP_ID_SHELL);
    if (binding->dirty[off] != mask || ctx->draw[0][off] != mask ||
        gfx2_present_draw(a, 0, 1, 2, 2, 1) || banks[dp][0][off] != 0x60 ||
        binding->dirty[off] != 0x06 ||
        gfx2_present_draw(a, 0, 5, 2, 2, 1) || banks[dp][0][off] != mask)
        pc98_host_exit(11);
#ifdef MODE_LAYERS
    u32 scan;
    if (gfx2_screen_surface(a,0,GFX2_ROLE_DISPLAY,&scan)) pc98_host_exit(20);
    if (!exchange_row(a,scan,1,2,NULL,plane_pixel,3,3)) pc98_host_exit(6);
#endif
}

static void copies_case(u32 a, u32 gen, u32 draw)
{
    static const u8 pattern[4][4] = {{1,2,3,4},{5,6,7,8},{9,10,11,12},{13,14,15,0}};
    const int delta[][2] = {{0,1},{0,-1},{1,0},{-1,0}};
    struct gfx2_binding *b = &gfx2_active()->head[0].binding;
    struct pc98_planar_ctx *ctx = b->screen.ctx;
    for (unsigned d = 0; d < 4; ++d) {
        GFX2_Op put = {.op=GFX2_OP_HOSTDATA, .dst=draw, .dx=32, .dy=5,
                       .dw=4,.dh=4,.pitch=4,.data=(u32)pattern};
        run_op(a, gen, &put);
        int sx = delta[d][0] < 0, sy = delta[d][1] < 0;
        int dx = sx + delta[d][0], dy = sy + delta[d][1];
        GFX2_Op copy = {.op=GFX2_OP_COPY, .src=draw, .dst=draw, .sx=32+sx, .sy=5+sy,
                        .dx=32+dx, .dy=5+dy, .dw=3,.sw=3,.dh=3,.sh=3,.rop=GFX2_ROP_SRCCOPY};
        run_op(a, gen, &copy);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x) {
                u8 v = x >= dx && x < dx+3 && y >= dy && y < dy+3 ?
                       pattern[y-dy+sy][x-dx+sx] : pattern[y][x];
                for (int p = 0; p < 4; ++p)
                    if (((ctx->draw[p][(5+y)*GFX_BPL+4] >> (7-x)) & 1) != ((v >> p) & 1))
                        pc98_host_exit(11);
            }
    }
    u8 values[] = {0,3,3,0,0,3,3,0};
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA, .dst=draw, .dx=32, .dy=15,
                   .dw=8,.dh=1,.pitch=8,.data=(u32)values};
    run_op(a, gen, &put);
    GFX2_Op copy = {.op=GFX2_OP_COPY, .src=draw, .dst=draw, .sx=32,.sy=15,.dx=48,.dy=15,
                    .dw=8,.sw=8,.dh=1,.sh=1,.rop=GFX2_ROP_SRCCOPY,
                    .flags=GFX2_F_SRCKEY,.skey={0,0}};
    GFX2_Op outside = {.op=GFX2_OP_FILL,.dst=draw,.dx=56,.dy=15,.dw=1,.dh=1,
                       .fg.v=3,.rop=GFX2_ROP_PATCOPY};
    run_op(a, gen, &outside);
    run_op(a, gen, &copy);
    unsigned off = 15*GFX_BPL+6;
    if (b->dirty[off] != 0x66 || b->dirty[off+1] != 0x80 ||
        gfx2_present_draw(a,0,48,15,8,1) || b->dirty[off] || b->dirty[off+1] != 0x80 ||
        banks[dp][0][off] != 0x66 || banks[dp][0][off+1] ||
        gfx2_present_draw(a,0,56,15,1,1) || banks[dp][0][off+1] != 0x80)
        pc98_host_exit(11);
}

struct screen_image {
    u8 draw[4][GFX_PLANE_SZ], saved[4][GFX_PLANE_SZ], dirty[GFX_PLANE_SZ];
    u8 banks[2][4][GVRAM_PLANE_SIZE], client[MEM_GFX_BB_SIZE], dac[256][3];
};
static struct screen_image image;

static void snapshot(struct pc98_planar_ctx *ctx)
{
    unsigned bytes = ctx->height * GFX_BPL;
    for (unsigned p = 0; p < 4; ++p) {
        kmemcpy(image.draw[p], ctx->draw[p], bytes);
        kmemcpy(image.saved[p], ctx->saved[p], bytes);
    }
    kmemcpy(image.dirty, gfx2_active()->head[0].binding.dirty, bytes);
    kmemcpy(image.banks, banks, sizeof(banks));
    kmemcpy(image.client, client, sizeof(client));
    kmemcpy(image.dac, dac, sizeof(dac));
}

static int same_screen(struct pc98_planar_ctx *ctx)
{
    unsigned bytes = ctx->height * GFX_BPL;
    for (unsigned p = 0; p < 4; ++p)
        if (memcmp(image.draw[p], ctx->draw[p], bytes) ||
            memcmp(image.saved[p], ctx->saved[p], bytes)) return 0;
    return !memcmp(image.dirty, gfx2_active()->head[0].binding.dirty, bytes) &&
           !memcmp(image.banks, banks, sizeof(banks)) &&
           !memcmp(image.client, client, sizeof(client)) && !memcmp(image.dac, dac, sizeof(dac));
}

static void partial_edges(u32 a, u32 gen, u32 draw, unsigned height)
{
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    static const unsigned positions[] = {0, 7, 639};
    static const u8 data[] = {9, 6};
    for (unsigned i = 0; i < 3; ++i) {
        unsigned x = positions[i], y = height-1, w = i == 1 ? 2 : 1;
        GFX2_Op put = {.op=GFX2_OP_HOSTDATA,.dst=draw,.dx=x,.dy=y,
                       .dw=w,.dh=1,.pitch=2,.data=(u32)data};
        run_op(a, gen, &put);
        unsigned byte = y*GFX_BPL + x/8;
        for (unsigned p = 0; p < 4; ++p)
            banks[dp][p][byte] = ~ctx->saved[p][byte];
        snapshot(ctx);
        for (unsigned j = 0; j < w; ++j) {
            unsigned off = y*GFX_BPL + (x+j)/8;
            u8 mask = 0x80 >> ((x+j)%8);
            for (unsigned p = 0; p < 4; ++p) {
                u8 value = (image.saved[p][off] & ~mask) | ((data[j] >> p & 1) ? mask : 0);
                image.saved[p][off] = image.banks[dp][p][off] = value;
            }
            image.dirty[off] &= ~mask;
        }
        unsigned flips = dp_writes;
        if (gfx2_present_draw(a,0,x,y,w,1) || !same_screen(ctx) ||
            dp_writes != flips || wp != (dp^1)) pc98_host_exit(7);
    }
}

static void old_entries(u32 a, u32 gen, u32 draw)
{
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    unsigned writes = dp_writes;
    for (unsigned p = 0; p < 4; ++p) kmemset(bb[p], 0x5a, 4);
    snapshot(ctx);
    for (unsigned p = 0; p < 4; ++p) {
        kmemset(image.saved[p], 0x5a, 4);
        kmemset(image.banks[dp][p], 0x5a, 4);
    }
    gfx_add_dirty_rect(0, 0, 32, 1);
    gfx_present_dirty();
    int legacy_matches = same_screen(ctx) && dp_writes == writes;
    GFX2_Op one = {.op=GFX2_OP_FILL, .dst=draw, .dw=1, .dh=1,
                   .fg.v=15, .rop=GFX2_ROP_PATCOPY};
    run_op(a, gen, &one);
    if (gfx2_present_draw(a, 0, 0, 0, 1, 1) || dp_writes != writes) pc98_host_exit(12);
    for (unsigned p = 0; p < 4; ++p)
        if ((ctx->saved[p][0] & 0x7f) != 0x5a || (banks[dp][p][0] & 0x7f) != 0x5a)
            pc98_host_exit(16);
    for (unsigned p = 0; p < 4; ++p)
        if (ctx->saved[p][0] != 0xda ||
            memcmp(ctx->saved[p], banks[dp][p], ctx->height * GFX_BPL)) pc98_host_exit(12);
    if (!legacy_matches) pc98_host_exit(12);
    for (unsigned p = 0; p < 4; ++p) kmemset(bb[p], 0xa5, 4);
    gfx_add_dirty_rect(0, 0, 32, 1);
    snapshot(ctx);
    writes = output_count;
    unsigned calls = raster_calls;
    GFX_RasterPalTable table = {.count=1};
    gfx_hardware_scroll(1);
    gfx_hardware_scroll(0);
    gfx_present_raster(&table);
    if (output_count != writes || raster_calls != calls || !same_screen(ctx)) pc98_host_exit(12);
    one.dx = 1;
    run_op(a, gen, &one);
    if (gfx2_present_draw(a, 0, 1, 0, 1, 1)) pc98_host_exit(12);
    for (unsigned p = 0; p < 4; ++p)
        if (memcmp(ctx->saved[p], banks[dp][p], ctx->height * GFX_BPL)) pc98_host_exit(12);
}

static void check_pixels(u32 a, u32 gen, u32 draw, unsigned height)
{
    u8 values[16];
    for (unsigned i = 0; i < 16; ++i) values[i] = i;
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA, .dst=draw, .dy=height-1,
                   .dw=16, .dh=1, .data=(u32)values, .pitch=16};
    run_op(a, gen, &put);
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    unsigned off = (height-1) * GFX_BPL;
    for (unsigned plane = 0; plane < 4; ++plane) {
        for (unsigned x = 0; x < 16; ++x) {
            u8 mask = 0x80 >> (x & 7);
            if (!!(ctx->draw[plane][off + x/8] & mask) != ((x >> plane) & 1))
                pc98_host_exit(6);
        }
    }
    for (unsigned plane = 0; plane < 4; ++plane)
        banks[dp][plane][off] = 0xfe;
    unsigned writes = dp_writes;
    if (gfx2_present_draw(a, 0, 7, height-1, 2, 1) || dp_writes != writes ||
        wp != (dp ^ 1)) pc98_host_exit(7);
    for (unsigned plane = 0; plane < 4; ++plane)
        if (banks[dp][plane][off] != ((7 >> plane) & 1) ||
            banks[dp][plane][off+1] != (((8 >> plane) & 1) << 7) ||
            banks[wp][plane][off] || banks[wp][plane][off+1]) pc98_host_exit(7);
    if (height == 400) {
        check_batch(a, gen, draw);
        check_sparse(a, gen, draw);
        copies_case(a, gen, draw);
    }
    rows_case(a, gen, draw, height);
    GFX2_Op fill = {.op=GFX2_OP_FILL, .dst=draw, .dw=640, .dh=height,
                    .fg.v=5, .rop=GFX2_ROP_PATCOPY};
    fill.dh = 1;
    run_op(a, gen, &fill);
    if (gfx2_present_draw(a, 0, 0, 0, 640, 1) || dp_writes != writes) pc98_host_exit(8);
    static u8 expected[4][GVRAM_PLANE_SIZE];
    unsigned bytes = height * GFX_BPL;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned p = 0; p < 4; ++p)
            kmemset(banks[bank][p]+bytes, 0xa5, GVRAM_PLANE_SIZE-bytes);
    fill.dh = height;
    for (unsigned turn = 0; turn < 2; ++turn) {
        fill.fg.v = turn ? 10 : 5;
        run_op(a, gen, &fill);
        for (unsigned p = 0; p < 4; ++p) {
            kmemset(expected[p], (fill.fg.v >> p & 1) ? 255 : 0, bytes);
            kmemset(expected[p]+bytes, 0xa5, GVRAM_PLANE_SIZE-bytes);
        }
        flip_image = expected;
        flip_bytes = bytes;
        expected_flip_dp = turn ? GDC_PAGE_0 : GDC_PAGE_1;
        expected_flip_wp = expected_flip_dp;
        unsigned samples = flip_samples;
        if (gfx2_present_draw(a, 0, 0, 0, 640, height) || dp_writes != ++writes ||
            flip_samples != samples+1) pc98_host_exit(8);
        if (flip_errors) pc98_host_exit(17);
        if (dp != expected_flip_dp || wp != (expected_flip_wp ^ 1)) pc98_host_exit(8);
        flip_image = 0;
        for (unsigned p = 0; p < 4; ++p)
            if (memcmp(banks[dp][p], expected[p], GVRAM_PLANE_SIZE) ||
                memcmp(banks[wp][p]+bytes, expected[p]+bytes, GVRAM_PLANE_SIZE-bytes))
                pc98_host_exit(8);
        old_entries(a, gen, draw);
        partial_edges(a, gen, draw, height);
    }
    run_op(a, gen, &fill);
    if (gfx2_present_draw(a, 0, 1, 1, 1, 1) ||
        gfx2_present_draw(a, 0, 0, 0, 640, height) || dp_writes != writes)
        pc98_host_exit(8);
}

static void layered(u32 a, u32 gen, u32 draw)
{
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    struct layer_head *h = gfx2_active()->head[0].binding.layers;
    struct layer_candidate cursor = {.visible=1, .box={0,1,2,1}, .x=0, .y=1, .w=2, .h=1,
                                     .cursor={.owner=LEDGER_OWNER_KERNEL,.n=1,.bytes=8}};
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL,1,0,0,0,&cursor.cursor.pfn)) pc98_host_exit(20);
    h->colors.count = 16;
    h->colors.logical[1] = 0xff0000;
    u32 *pixels = P2V(cursor.cursor.pfn << 12);
    pixels[0] = pixels[1] = 0xffff0000;
    if (layer_set(h, 1, &cursor, 1000000)) pc98_host_exit(20);

    GFX2_Op fill = {.op=GFX2_OP_FILL, .dst=draw, .dw=640, .dh=ctx->height,
                    .fg.v=2, .rop=GFX2_ROP_PATCOPY};
    run_op(a, gen, &fill);
    snapshot(ctx);
    unsigned writes = wp_writes;
    if (gfx2_present(a,0,0,0,16,3)!=OS32_ERR_BUSY || !same_screen(ctx) || wp_writes != writes)
        pc98_host_exit(20);

    for (int p = 0; p < 4; ++p) kmemset(bb[p], 0x55, 3 * GFX_BPL);
    gfx_add_dirty_rect(0, 0, 16, 3);
    gfx_present_dirty();
    for (int p = 0; p < 4; ++p)
        if (ctx->saved[p][GFX_BPL] != 0x55 ||
            banks[dp][p][GFX_BPL] != (p ? 0x15 : 0xd5)) pc98_host_exit(21);
    // One CLIENT page pair and one front_row pair for the middle row only.
    if (wp_writes != writes + 4 || wp != (dp ^ 1)) pc98_host_exit(22);

    if (gfx2_present_draw(a,0,1,1,2,1)) pc98_host_exit(23);
    for (int p = 0; p < 4; ++p) {
        u8 base = p == 1 ? 0x75 : 0x15;
        if (ctx->saved[p][GFX_BPL] != base ||
            banks[dp][p][GFX_BPL] != ((base & 0x3f) | (p ? 0 : 0xc0))) pc98_host_exit(23);
    }

    run_op(a, gen, &fill);
    unsigned back = dp ^ 1;
    if (gfx2_present_draw(a,0,0,0,640,ctx->height) || dp != back) pc98_host_exit(24);
    for (int p = 0; p < 4; ++p)
        if (ctx->saved[p][GFX_BPL] != (p == 1 ? 255 : 0) ||
            banks[dp][p][GFX_BPL] != (u8[]){0xc0,0x3f,0,0}[p]) pc98_host_exit(24);
    if (layer_set(h, 1, &(struct layer_candidate){0}, 1000000)) pc98_host_exit(20);
    static const u8 pair[] = {235,128,235,128};
    struct overlay_state video = {.image={.fmt=1,.w=1,.h=1,.n=1,.snapshot={pair},.pitch={4}},
        .blit={.src={0,0,1,1},.target={0,1,1,1},.op=3,.filter=1}};
    h->colors.logical[3] = 0xffffff;
    struct layer_candidate c = {.visible=1,.box={0,1,1,1},.video=&video.image};
    if (layer_set(h,0,&c,1000000) || banks[dp][0][GFX_BPL]!=0x80 || ctx->saved[0][GFX_BPL] ||
        layer_set(h,0,&(struct layer_candidate){0},1000000) || banks[dp][0][GFX_BPL])
        pc98_host_exit(24);
}

static void packed_fills(void)
{
    u8 row[101], ref[101];
    GFX2_Op op = {.op=GFX2_OP_FILL, .rop=GFX2_ROP_PATCOPY};
    struct gfx2_exec ex = {.op=&op, .dv={.base=row+1, .pitch=100}};
    struct gfx2_rect touched;
    for (int cpp = 1; cpp <= 4; cpp *= 2) {
        ex.dv.fmt = cpp == 1 ? GFX2_FMT_INDEX8 :
                    cpp == 2 ? GFX2_FMT_RGB565 : GFX2_FMT_ARGB8888;
        for (int x = 0; x < 8; ++x)
            for (int w = 1; w <= 17; ++w)
                // No color-dependent branches. Cover every byte value in
                // every lane with distinct neighbors to detect byte swaps.
                for (u32 v = 0; v < 256; ++v) {
                    op.fg.v = v * 0x01010101u ^ 0x3ca5f000u;
                    ex.clip = (struct gfx2_rect){x, 0, w, 1};
                    kmemset(row, 0x69, sizeof(row));
                    kmemset(ref, 0x69, sizeof(ref));
                    for (int i = x; i < x+w; ++i)
                        gfx2_px_write(ref+1+i*cpp, ex.dv.fmt, op.fg.v);
                    FAIL_IF(gfx2_sw_fill(&ex, &touched) || memcmp(row, ref, sizeof(row)),
                            "packed fill bytes");
                }
    }
}

static void changed_fill(void *ctx, const struct gfx2_rect *r)
{
    FAIL_IF(memcmp(ctx, r, sizeof(*r)), "fill damage");
}

static void planar_fills(void)
{
    u8 planes[4][4];
    struct pc98_planar_ctx ctx = {.draw={planes[0], planes[1], planes[2], planes[3]}};
    GFX2_Op op = {.op=GFX2_OP_FILL, .rop=GFX2_ROP_PATCOPY};
    struct gfx2_exec ex = {.op=&op};
    struct native_changes changes = {&ex.clip, changed_fill};
    for (int x = 0; x < 8; ++x)
        for (int w = 1; w <= 17; ++w)
            for (int v = 0; v < 16; ++v) {
                kmemset(planes, 0xa5, sizeof(planes));
                ex.clip = (struct gfx2_rect){x, 0, w, 1};
                op.fg.v = v;
                FAIL_IF(pc98_native_run(&ctx, &ex, &changes), "planar fill");
                for (int i = 0; i < 32; ++i) {
                    u8 mask = 0x80u >> (i & 7);
                    for (int b = 0; b < 4; ++b) {
                        int bit = i >= x && i < x+w ? v & (1 << b) : 0xa5 & mask;
                        FAIL_IF(!!(planes[b][i/8] & mask) != !!bit, "planar fill bits");
                    }
                }
            }
}

void _start(void)
{
    u32 a, gen, draw, display;
    pc98_base_init();
    packed_fills();
    planar_fills();
    if (gfx_enter_for(owner, 1, &a, &gen)) pc98_host_exit(1);
    if (gfx_osri_view("test.osri", 0, owner) || loads != 1 || shows != 1) pc98_host_exit(9);
    struct gfx_kernel_fb fb;
    if (gfx_kernel_framebuffer(&fb)) pc98_host_exit(9);
    for (unsigned p=0; p<4; ++p)
        if (fb.planes[p][GFX_PLANE_SZ-1]) pc98_host_exit(9);
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(2);
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    snapshot(ctx);
    u32 raw_client;
    if (gfx2_screen_surface(a,0,GFX2_ROLE_CLIENT,&raw_client) || raw_client == draw ||
        gfx2_present(a,0,0,0,1,1)!=OS32_ERR_BUSY || !same_screen(ctx)) pc98_host_exit(12);
    if (gfx_osri_view("test.osri", 0, owner) != OS32_ERR_BUSY || loads != 1 || shows != 1 ||
        !same_screen(ctx)) pc98_host_exit(9);
    check_pixels(a, gen, draw, 400);
#ifdef MODE_LAYERS
    struct gfx2_binding *b = &gfx2_active()->head[0].binding;
    u32 white = 0xffffff;
    if (gfx2_screen_surface(a,0,GFX2_ROLE_DISPLAY,&display) || !mode_entry(a,display,0) ||
        gfx2_palette(a,7,1,&white) || edge_video(b->layers,(GXRect){0,199,1,2}))
        pc98_host_exit(20);
    struct layer_candidate cursor = {.visible=1,.box={1,200,1,1},.x=1,.y=200,.w=1,.h=1};
    if (pages_alloc(&cursor.cursor,4)) pc98_host_exit(20);
    *(u32 *)P2V(cursor.cursor.pfn << 12) = 0xffffffff;
    if (layer_set(b->layers,1,&cursor,1000000)) pc98_host_exit(20);
    snapshot(ctx);
    unsigned writes = wp_writes;
    if (gfx2_flip(a,0,display,0,1) != OS32_ERR_INVAL || wp_writes != writes ||
        !same_screen(ctx)) pc98_host_exit(20);
    reevaluations = 0;
    if (gfx2_mode_set(a,0,1,2,display) || reevaluations != 1 || reevaluated != b->layers ||
        b->layers->current[0].box.h != 1 || b->layers->current[1].box.w ||
        gfx2_screen_surface(a,0,GFX2_ROLE_DISPLAY,&display) ||
        gfx2_mode_set(a,0,1,1,display) || reevaluations != 2 || reevaluated != b->layers ||
        b->layers->current[0].box.h != 2 || b->layers->current[1].box.w != 1)
        pc98_host_exit(20);
    if ((banks[dp][0][200*GFX_BPL] & 0xc0) != 0xc0) pc98_host_exit(6);
    if (layer_set(b->layers,1,&(struct layer_candidate){0},1000000) ||
        layer_set(b->layers,0,&(struct layer_candidate){0},1000000)) pc98_host_exit(20);
    pages_free(&cursor.cursor);
#endif
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
        gfx2_mode_set(a, 0, 1, 2, display) ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(2);
    check_pixels(a, gen, draw, 200);
    const struct native_ops *ops = gfx_backend_pc98.native_ops;
    struct native_ops incomplete = *ops;
    incomplete.front_row = NULL;
    gfx_backend_pc98.native_ops = &incomplete;
    if (gfx2_adapter_register(display_provider_for(&gfx_backend_pc98), 0) != OS32_ERR_INVAL)
        pc98_host_exit(2);
    gfx_backend_pc98.native_ops = ops;

    ctx = pc98_planar_ctx();
    int off = 200 * GFX_BPL - 1;
    u8 indices[] = {1, 2, 4, 8, 15, 0, 3, 5}, base[8];
    u8 neighbor[4], original[4];
    for (int p = 0; p < 4; ++p) {
        neighbor[p] = banks[dp][p][off-1];
        original[p] = ctx->saved[p][off] = 1 << p;
    }
    if (ops->front_row(ctx, 632, 199, 8, indices) ||
        ops->base_row(ctx, 632, 199, 8, base) || wp != (dp ^ 1))
        pc98_host_exit(6);
    for (int p = 0; p < 4; ++p)
        if (banks[dp][p][off] != (u8[]){0x8b, 0x4a, 0x29, 0x18}[p] ||
            banks[dp][p][off-1] != neighbor[p] || ctx->saved[p][off] != original[p])
            pc98_host_exit(6);
    if (memcmp(base, (u8[]){0, 0, 0, 0, 8, 4, 2, 1}, 8)) pc98_host_exit(6);
    layered(a, gen, draw);
    pc98_host_exit(0);
}
