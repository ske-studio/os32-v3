#define GFX2_EXT_DRAW_FIXTURE
#include "ext2d_surface.h"
#include "sys/dev/video/geforce/gf_draw_transfer.h"

static struct gf3_ctx g3;
static struct gf_v2 gf = {.g3=&g3};
static int registered, checks, emits, waited;
static u32 hw_pixel, completed;

bool gf_v2_scale_registered(u32 fmt) { return false; }
bool gf_v2_mask_registered(u32 fmt, u32 op, u8 alu)
{ return registered && fmt == GFX2_FMT_RGB565 && op == GFX2_OP_FILL && alu == 3; }
int gf_v2_rc(int rc) { return rc; }
int surface_for_gf3(struct gf_v2 *g, const struct gfx2_surf *s, struct gf3_surface *out)
{ *out = (struct gf3_surface){0}; return 0; }
int gf3_surface_check(struct gf3_ctx *ctx, const struct gf3_surface *s, struct gf3_rect r,
                      enum gf3_surface_use use, struct gf3_format *fmt, struct gf3_span *span)
{ return use == GF3_USE_GDI ? 0 : GF3_EFORMAT; }
int gf_draw_plan(struct gf_v2 *g, const struct gfx2_exec *e, const struct gf3_surface *s,
                 const struct gf3_surface *d, struct gf_draw_copy *out) { __builtin_trap(); }
int gf3_transfer_check(struct gf3_ctx *g, const struct gf3_surface *s, struct gf3_rect r,
                       bool up, bool *staging) { __builtin_trap(); }

static int check_hw(void *ctx, const struct gfx2_exec *e)
{
    struct gf_draw_copy copy = {0};
    if (e->op->op == GFX2_OP_READBACK || e->op->op == GFX2_OP_HOSTDATA) return 0;
    ++checks;
    return gf_v2_plan(&gf, e, &copy);
}
static int read_hw(void *ctx, const struct gfx2_exec *e, u8 *buf)
{
    gfx2_px_write(buf, e->sv.fmt, hw_pixel);
    return 0;
}
static int emit_hw(void *ctx, const struct gfx2_exec *e, u32 f)
{
    ++emits;
    if (e->op->op == GFX2_OP_HOSTDATA) hw_pixel = gfx2_px_read(e->cpu, e->dv.fmt);
    else hw_pixel = (hw_pixel & ~e->planemask) | (e->op->fg.v & e->planemask);
    return 0;
}
static int mark_hw(void *ctx, u32 f, u32 dl) { return 0; }
static int kick_hw(void *ctx) { return 0; }
static int wait_hw(void *ctx, u32 f, u32 dl) { ++waited; completed=f; return 0; }
static int state_hw(void *ctx, u32 *done, u32 *failed) { *done=completed; *failed=0; return 0; }

static u8 draw_pixel;
static unsigned dirty, native_checks;
int gfx2_binding_get(struct gfx2_adapter *a, u32 head, struct gfx2_binding **out)
{
    *out = &a->head[head].binding;
    return 0;
}
void gfx2_dirty_mark(void *ctx, const struct gfx2_rect *r) {
    if (ctx != &device->head[0].binding || r->x || r->y || r->w != 1 || r->h != 1) __builtin_trap();
    ++dirty;
}
static int check_native(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    ++native_checks;
    *how = GFX2_HOW_NOSUPPORT;
    return 0;
}
static int draw_rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    if (r->x || r->y || r->w != 1 || r->h != 1) return OS32_ERR_INVAL;
    if (write) draw_pixel = device->head[0].binding.screen.display_fmt ? *p : *p & 15;
    else *p = draw_pixel;
    return 0;
}
static int packed_draw(void)
{
    static const struct native_ops ops = {.check_native=check_native, .rows=draw_rows};
    struct gfx2_binding *b = &device->head[0].binding;
    b->ops = &ops;
    b->screen.display_fmt = b->screen.transfer_fmt = GFX2_FMT_INDEX8;
    u32 dst = alias(&draw_pixel, 1, 1, GFX2_FMT_INDEX8, 1, GFX2_ROLE_DRAW);
    GFX2_MaskedRop m = {.h={1,sizeof(m)}, .op={.op=GFX2_OP_FILL,.dst=dst,.dw=1,.dh=1,
        .fg.v=15,.rop=GFX2_ROP_PATCOPY}, .planemask=255};
    u32 how, f = device->fence.issued;
    if (gfx2_check_actual(device->index,device->gen,&m.op,&how) || how != GFX2_HOW_SW ||
        submit(&m.op,1) || draw_pixel != 15 || dirty != 1) return 7;
    unsigned seen = native_checks;
    draw_pixel = 0xac;
    if (execute(&m.h) || draw_pixel != 15 || dirty != 2) return 7;
    draw_pixel = 0xac;
    m.planemask = 7;
    if (execute(&m.h) || draw_pixel != 0xaf || dirty != 3) return 7;
    m.planemask = 0;
    if (execute(&m.h)) return 7;
    m.planemask = 255; m.op.dx = 1;
    if (execute(&m.h) || draw_pixel != 0xaf || dirty != 3 || native_checks != seen ||
        device->fence.issued != f) return 7;
    b->screen.display_fmt = GFX2_FMT_PLANAR4;
    m.op.dx = 0;
    draw_pixel = 0;
    if (execute(&m.h) || draw_pixel != 15 || dirty != 4) return 7;
    GFX2_Composite c = {.h={GFX2_EXT_COMPOSITE,sizeof(c)}, .dst=dst,
        .src_kind=GFX2_SRC_SOLID, .rule=GFX2_RULE_SRC, .solid=0xff000000, .w=1, .hgt=1};
    if (execute(&c.h) || draw_pixel != 0 || dirty != 5 ||
        native_checks != seen || device->fence.issued != f) return 7;
    return 0;
}
static int lines(void)
{
    u8 original[81], pixels[81];
    u32 dst = alias(pixels,9,9,GFX2_FMT_INDEX8,9,GFX2_ROLE_CLIENT);
    GFX2_MaskedRop m = {.h={1,sizeof(m)},.op={.op=GFX2_OP_LINE,.dst=dst,.dx=4,.dy=4,
        .fg.v=0xf3,.rop=GFX2_ROP_PATCOPY}};
    static const i32 ends[][2] = {{0,4},{8,4},{4,0},{4,8},{8,6},{6,8},{2,8},{0,6},
        {0,2},{2,0},{6,0},{8,2},{4,4}};
    static const u32 masks[] = {0,255,0x55};
    for (unsigned i=0; i<sizeof(ends)/sizeof(ends[0]); ++i) {
        m.op.sx=ends[i][0]; m.op.sy=ends[i][1];
        kmemset(pixels,0xac,sizeof(pixels));
        if (submit(&m.op,1)) return 8;
        kmemcpy(original,pixels,sizeof(original));
        if (original[m.op.sy*9+m.op.sx]!=0xac) return 8;
        for (unsigned j=0;j<3;++j) {
            kmemset(pixels,0xac,sizeof(pixels));
            m.planemask=masks[j];
            if (execute(&m.h)) return 8;
            for (unsigned k=0;k<sizeof(pixels);++k)
                if (pixels[k]!=((original[k]&m.planemask)|(0xacu&~m.planemask))) return 8;
        }
    }
    return 0;
}

static int planar_aliases(void)
{
    u8 pixel = 0x5a;
    u32 display = alias(&pixel, 1, 1, GFX2_FMT_PLANAR4, 1, GFX2_ROLE_DISPLAY);
    u32 client = alias(&pixel, 1, 1, GFX2_FMT_PLANAR4, 1, GFX2_ROLE_CLIENT);
    u32 gen = device->gen, fence = device->fence.issued;
    GFX2_MaskedRop m = {.h={GFX2_EXT_MASKED_ROP,sizeof(m)}, .op={.op=GFX2_OP_FILL,
        .dw=1,.dh=1,.fg.v=15,.rop=GFX2_ROP_PATCOPY}};
    const u32 planar[] = {display, client};
    for (unsigned i = 0; i < sizeof(planar)/sizeof(planar[0]); ++i) {
        m.op.dst = planar[i];
        m.planemask = 15;
        if (execute(&m.h) != OS32_ERR_INVAL) return 11;
        m.planemask = 0;
        if (execute(&m.h) != OS32_ERR_INVAL) return 11;
    }
    if (pixel != 0x5a || device->state != GFX2_AD_OK ||
        device->gen != gen || device->fence.issued != fence) return 11;
    return 0;
}

static int test(void)
{
    int rc = lines();
    if (!rc) rc = packed_draw();
    if (!rc) rc = planar_aliases();
    if (rc) return rc;
    u8 copy_pixels[] = {0xab,0x12,0x4c,0x36};
    u32 id = alias(copy_pixels,4,1,GFX2_FMT_INDEX8,4,GFX2_ROLE_CLIENT);
    GFX2_MaskedRop copy = {.h={1,sizeof(copy)},.planemask=15,.op={.op=GFX2_OP_COPY,
        .src=id,.dst=id,.dx=1,.sw=3,.dw=3,.sh=1,.dh=1,.rop=GFX2_ROP_SRCCOPY,
        .flags=GFX2_F_SRCKEY,.skey={0x12,0x12}}};
    if (execute(&copy.h) || copy_pixels[1]!=0x1b || copy_pixels[2]!=0x4c ||
        copy_pixels[3]!=0x3c) return 9;
    const u32 masks[] = {0, 0xff, 0x55};
    u8 initial[] = {0xab,0x12,0x4c,0x36}, expected[4];
    GFX2_MaskedRop fill = {.h={1,sizeof(fill)}, .op={.op=GFX2_OP_FILL,.dst=id,
        .dw=4,.dh=1,.fg.v=0xbc,.rop=GFX2_ROP_PATCOPY}};
    for (unsigned op = 0; op < 2; ++op) {
        GFX2_MaskedRop *cmd = op ? &fill : &copy;
        u32 how;
        kmemcpy(copy_pixels, initial, sizeof(initial));
        if (gfx2_check_actual(device->index,device->gen,&cmd->op,&how) ||
            how != GFX2_HOW_SW || submit(&cmd->op,1)) return 10;
        kmemcpy(expected, copy_pixels, sizeof(expected));
        for (unsigned j = 0; j < 3; ++j) {
            cmd->planemask = masks[j];
            kmemcpy(copy_pixels, initial, sizeof(initial));
            if (execute(&cmd->h)) return 10;
            for (unsigned k = 0; k < sizeof(initial); ++k)
                if (copy_pixels[k] != ((expected[k] & masks[j]) | (initial[k] & ~masks[j]))) return 10;
        }
    }
    u8 pixels[8] = {0x14,0xac};
    u32 dst = alias((u8 *)pixels, 4, 1, GFX2_FMT_RGB565, 8, GFX2_ROLE_CLIENT);
    struct gfx2_surf *s = &gfx2_surfs[dst % GFX2_MAX_SURFACES];
    GFX2_MaskedRop m = {.h={1,sizeof(m)}, .op={.op=GFX2_OP_FILL, .dst=dst,
        .dw=1,.dh=1,.fg.v=0x3489,.rop=GFX2_ROP_PATCOPY}, .planemask=0x55aa};
    static GfxBackendV2 be;
    be = *device->be;
    be.check=check_hw; be.readback=read_hw; be.emit=emit_hw; be.fence_emit=mark_hw; be.kick=kick_hw;
    be.fence_wait=wait_hw; be.fence_state=state_hw;
    device->be=&be;
    s->pool=GFX2_POOL_VRAM;
    struct gfx_provider provider = *device->provider;
    device->provider=&provider;
    u32 want = (0xac14 & ~0x55aau) | (0x3489 & 0x55aa);
    if (execute(&m.h) || checks || emits || gfx2_px_read(pixels,GFX2_FMT_RGB565) != want) return 2;
    provider.ext2d_hw = 6;
    GFX2_ExtCaps caps;
    if (gfx2_ext_caps(device->index, device->gen, 1, &caps) ||
        !caps.hw || caps.now_hw || !caps.now_sw || !caps.exact) return 3;
    if (execute(&m.h) || checks != 1 || emits || gfx2_px_read(pixels,GFX2_FMT_RGB565) != want) return 4;
    registered = 1;
    provider.ext2d_now = 2;
    hw_pixel=0xac14;
    if (gfx2_ext_caps(device->index, device->gen, 1, &caps) || !caps.now_hw ||
        execute(&m.h) || emits != 1 || waited != 1 || hw_pixel != want) return 4;
    m.op.rop = 0x5a;
    if (execute(&m.h) || emits != 1) return 4;
    s->kva = NULL;
    u32 fence = device->fence.issued;
    u32 expected_v = hw_pixel ^ (m.op.fg.v & m.planemask);
    if (execute(&m.h) || emits != 2 || waited != 2 || hw_pixel != expected_v ||
        device->fence.issued != fence + 1) return 5;
    m.op.rop=GFX2_ROP_PATCOPY; m.planemask=~0u;
    if (execute(&m.h) || emits != 3 || waited != 3 || hw_pixel != m.op.fg.v) return 5;
    s->kva=(u8 *)pixels;
    m.planemask=0; m.op.dw=0;
    if (execute(&m.h) != OS32_ERR_INVAL) return 6;
    m.op.dw=1;
    if (execute(&m.h) || emits != 3) return 6;
    return 0;
}
int probe(void) { return start_provider() ? 1 : test(); }
