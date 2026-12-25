/* Reuse the analog transaction fixture, with real cursor MMIO and layer_set. */
#define GF_CURSOR_LAYER_TEST
#include "gfx2_gf_pll.c"
#include "sys/dev/video/geforce/gf_draw_transfer.h"
#include "sys/hal/gfx/v2/layer_private.h"
#include "sys/hal/gfx/v2/video.h"
#include "kstring.h"

struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];
struct gfx2_adapter *gfx2_adapter_get(u32 id) { return id ? NULL : gfx2_adapters; }
int gfx2_caller_get(struct gfx2_caller *caller) { caller->app_id = 1; caller->owner = 1; return 0; }
i32 gfx_screen_owner(void) { return 1; }
int appslot_gui_present_ok(void) { return 1; }
u32 gfx2_pal[256];
int gfx2_session_colors(struct gfx2_adapter *a, const u32 **pal, u32 *colors) { __builtin_trap(); }
int gfx2_fence_wait_k(struct gfx2_adapter *a, u32 f, u32 dl) { __builtin_trap(); }

static u32 pixels[3][4096] __attribute__((aligned(4096)));
static u32 base[128][128] __attribute__((aligned(4096)));
static u32 front[2][128][128], ram[2][4096], row[4096];
static u32 ctl[2], index_reg[2], pos[2], shows[2], writes, maps, moves, early;
static int read_mmio(void *p, u32 bar, u32 reg, u32 width, u32 *v)
{
    unsigned i = (reg >> 13) & 1;
    reg -= i << 13;
    *v = reg == CR_INDEX + 1 && index_reg[i] == 0x31 ? ctl[i] :
         reg == 0x680300 ? pos[i] : 0;
    return 0;
}
static int write_mmio(void *p, u32 bar, u32 reg, u32 width, u32 v)
{
    unsigned i = (reg >> 13) & 1;
    reg -= i << 13;
    ++writes;
    if (reg == CR_INDEX) index_reg[i] = v;
    if (reg == CR_INDEX + 1 && index_reg[i] == 0x31) {
        ctl[i] = v;
        if (v & 1) ++shows[i];
    }
    if (reg == 0x680300) {
        if ((ctl[i] & 1) && pos[i] != v && maps) ++early;
        pos[i] = v;
        ++moves;
    }
    return 0;
}
int gf_vram_view_map(struct gf_vram_view *v, struct gf2_chan *ch,
                     u32 off, u32 len, volatile u8 **out)
{
    ++maps;
    v->mapped = true;
    *out = v->va = (volatile u8 *)ram[off / GF4_CURSOR_BYTES - 1];
    return 0;
}
int gf_vram_view_unmap(struct gf_vram_view *v) { v->mapped = false; return 0; }
static int put(void *ctx, int x, int y, u32 n, const void *data)
{
    struct gf_draw *d = ctx;
    kmemcpy(&front[d->head][y][x], data, 4*n);
    return 0;
}
static unsigned prepares;
static int observe_prepare(void *ctx, const struct layer_candidate *p, struct layer_res *r, u32 us)
{
    ++prepares;
    return gf_cursor_layers.prepare(ctx,p,r,us);
}
static struct layer_head layer[2];
static struct gf_draw draw[2];
static struct gfx2_binding binding[2];
static struct gfx2_surf alias = {.w=128,.h=128,.fmt=GFX2_FMT_XRGB8888};
static int rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    for (int i=0; i<r->h; ++i) kmemcpy(p+i*pitch, &base[r->y+i][r->x], r->w*4);
    return 0;
}
static const struct native_ops native = {.rows=rows,.front_row=put};
static struct layer_candidate candidate(int page, int x)
{
    int w = page == 2 ? 64 : 32;
    return (struct layer_candidate){.kind=1,.visible=1,.w=w,.h=w,.x=x,.y=2,
        .box={x,2,w,w},.cursor={.pfn=(uptr)pixels[page] >> 12,.n=w*w/1024,.bytes=w*w*4}};
}
static int set(int i, int page, int x)
{
    struct layer_candidate p = candidate(page,x);
    return layer_set(&layer[i],1,&p,1000000);
}
static int run_cursor(void)
{
    static const struct gf4_links links = {.admission=admission,.failed=failed_tx};
    static struct gf4_ctx c = {.state=&state,.ch=&channel,.ready=1,.legacy=&legacy,
        .links=&links,.accepting=1,.reusable=1,.limits_valid={1,1}};
    struct layer_io observed = gf_cursor_layers;
    observed.prepare = observe_prepare;
    ops.ctx = &c;
    ops.dpms_set = gf4_dpms_set;
    static const GfxBackendV2 power = {.dpms=gf_v2_dpms};
    gfx2_adapters[0] = (struct gfx2_adapter){.be=&power,.heads=2,.flags=GFX2_AF_ACTIVE,.state=GFX2_AD_OK};
    gfx2_adapters[0].head[0].binding.layers = &layer[0];
    foundation.io.read = read_mmio;
    foundation.io.write = write_mmio;
    foundation.io.timing.clock_us = clock_us;
    foundation.io.timing.wait_us = wait_us;
    pll_calls = 1;
    state.nmodes = 1;
    state.modes[0] = (struct gf4_mode){.id=5,.fmt=GF3_XRGB8888,.t={1000,10,11,12,13,10,11,12,13}};
    pixels[0][0] = 0xff223344;
    pixels[1][0] = 0x80402010;
    pixels[2][0] = 0xff556677;
    for (int i=0; i<2; ++i) {
        state.head[i] = (struct gf4_head_image){.enabled=1,.mode=state.modes[0],
            .route={.type=GF4_ANALOG,.head=i,.or_mask=1<<i,.head_mask=1<<i},
            .front={.fmt=GF3_XRGB8888},.cursor={.owner=&draw[i],.off=(i+1)*GF4_CURSOR_BYTES,
            .bytes=GF4_CURSOR_BYTES}};
        draw[i].head = i;
        binding[i] = (struct gfx2_binding){.alias=&alias,.ops=&native};
        layer[i] = (struct layer_head){.head=i,.bind=&binding[i],.bind_ctx=&draw[i],
            .io=&observed,.cpp=4,.row_bytes=sizeof(row),.row=(u8 *)row,
            };
        gf_cursor_layers.bind(NULL,i,&draw[i],&layer[i]);
        struct layer_candidate p = candidate(0,1);
        writes = maps = 0;
        if (gf_cursor_layers.prepare(&draw[i],&p,&layer[i].res[1],1000000) || writes || maps) return 1;
        if (set(i,0,1) || shows[i]!=1 || ram[i][0]!=pixels[0][0] || pos[i]!=0x20001) return 1;
    }
    maps = 0;
    if (gfx2_dpms(0,0,GFX2_DPMS_ON) || !(ctl[0]&1) || shows[1]!=1 ||
        gfx2_cursor_move(0,0,2,2) || !(ctl[0]&1) || pos[0]!=0x20002) return 1;
    if (gfx2_dpms(0,0,GFX2_DPMS_OFF) || (ctl[0]&1) ||
        gfx2_dpms(0,0,GFX2_DPMS_ON) || !(ctl[0]&1)) return 1;
    shows[0] = 0;
    prepares = maps = moves = writes = 0;
    if (set(0,0,3) || prepares!=1 || maps || moves!=1 || writes!=1 || pos[0]!=0x20003) return 1;
    if (set(0,2,4) || maps!=1 || early || shows[0]!=1 || ram[0][0]!=pixels[2][0] ||
        pos[0]!=0x20004) return 1;
    if (set(0,1,5) || (ctl[0]&1) || (front[0][2][5]&0xffffff)!=0x402010) return 1;
    if (set(0,2,6) || !(ctl[0]&1) || front[0][2][5] || ram[0][0]!=pixels[2][0]) return 1;
    shows[0] = shows[1] = 0;
    if (gf4_set_mode(&c,&state.head[0].route,5,&state.head[0].front,NULL,1000000) ||
        shows[0] || shows[1]!=1 || !(ctl[1]&1)) return 1;
    if (layer_head_stop(&layer[0],1000000) || layer_reeval(&layer[0],1000000) || shows[0]!=1) return 1;
    if (gf4_dpms_set(&c,0,GF4_OFF,1000000) || (ctl[0]&1) ||
        gf4_dpms_set(&c,0,GF4_ON,1000000) || shows[0]!=1 || shows[1]!=3) return 1;
    if (gf4_blank_set(&c,0,true,1000000) || (ctl[0]&1) ||
        gf4_blank_set(&c,0,false,1000000) || shows[0]!=2 || shows[1]!=5) return 1;
    layer[1].current[1].visible = 0;
    layer[0].res[1].issued = 0;
    if (gf4_blank_set(&c,0,true,1000000) || gf4_blank_set(&c,0,false,1000000) ||
        shows[0]!=2 || shows[1]!=5) return 1;
    state.head[1].mode.t.flags |= GF4_DBLSCAN;
    if (set(1,0,2) || layer[1].current[1].how!=GFX2_HOW_SW) return 1;
    if (gf4_blank_set(&c,0,true,1000000) || shows[1]!=5) return 1;
    /* Re-evaluation after power changes uses the current image. */
    if (gf4_blank_set(&c,0,false,1000000) || set(0,0,1) ||
        gf4_dpms_set(&c,0,GF4_OFF,1000000) || layer_reeval(&layer[0],1000000) ||
        set(0,2,3) || (ctl[0]&1) || (front[0][2][3]&0xffffff)!=0x556677) return 1;
    shows[0] = 0;
    if (gf4_dpms_set(&c,0,GF4_ON,1000000) || shows[0] ||
        layer_reeval(&layer[0],1000000) || shows[0]!=1 ||
        ram[0][0]!=pixels[2][0] || front[0][2][3]) return 1;
    if (gf4_blank_set(&c,0,true,1000000) || set(0,1,4) ||
        gf4_blank_set(&c,0,false,1000000) || shows[0]!=1 ||
        (front[0][2][4]&0xffffff)!=0x402010) return 1;
    gf_cursor_layers.unbind(&draw[0]);
    if (c.cursor_layer[0] || c.cursor_layer[1]!=&layer[1]) return 1;
    gf_cursor_layers.unbind(&draw[1]);
    return c.cursor_layer[1]!=NULL;
}
void cursor_start(void)
{
    __asm__ volatile("int $0x80"::"a"(1),"b"(run_cursor()));
    __builtin_unreachable();
}
