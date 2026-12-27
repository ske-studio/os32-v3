#include "sys/dev/video/geforce/gf_v2.h"
#include "sys/dev/video/geforce/display/api.h"
#include "kprintf.h"
struct gf_v2 gf_v2_inst;
static struct gf4_state state;
static struct gf4_route route;
static struct gf4_ctx c;
static struct gf4_test_ops ops;
static struct gf2_chan ch;
static struct gf_foundation foundation;
static u32 ticks, pal_calls, mode_id, saved_off, saved_id, saved_gen, fail_mode;
static u8 palette[768], lut[2][768];
static int fail_lut = -1;
static int start_rc;
const struct gf4_test_ops *gf_v2_disp(void) { return &ops; }
int gf_v2_deadline(struct gf2_chan *ch0, u32 us, u32 *dl) { (void)ch0; *dl=us; return 0; }
int gf_v2_start(struct gf_v2 *g, u32 dl) { (void)dl; if (!start_rc) g->lost=0; return start_rc; }
int gf_v2_rc(int rc) { return rc == GF4_ESTATE ? OS32_ERR_IO : rc; }
u32 gf_v2_route_index(const struct gf4_ctx *c0, const struct gf4_route *r) { (void)c0; (void)r; return 0; }
void __cdecl kprintf(u8 attr, const char *fmt, ...) { (void)attr; (void)fmt; }
void gf_irq_snapshot(struct gf_foundation *f, struct gf_irq_stats *s) { (void)f; *s=(struct gf_irq_stats){0}; s->vblank[0]=ticks; }
i32 gf4_palette_set(struct gf4_ctx *c0,u8 h,u32 first,u32 count,const u8 *rgb) { (void)c0; pal_calls++; if (fail_lut == h) return OS32_ERR_IO; for (u32 i=0;i<count*3;i++) lut[h][first*3+i]=palette[first*3+i]=rgb[i]; return 0; }
i32 gf4_flip_complete(struct gf4_ctx *c0,u8 h,u32 dl) { (void)dl; c0->hold[h].pending=0; return 0; }
static int set_mode(struct gf4_ctx *c0,const struct gf4_route *r,u32 id,const struct gf3_surface *s,const u8 *rgb,u32 dl)
{
    (void)dl;
    mode_id=id; saved_off=s->off; saved_id=s->reservation_id; saved_gen=s->generation;
    if (fail_mode) return -9;
    struct gf4_head_image *head=&c0->state->head[r->head];
    struct gf3_surface previous=head->front;
    bool enabled=head->enabled;
    head->enabled=1;
    head->front=*s;
    if (rgb && gf4_palette_set(c0,r->head,0,256,rgb)) {
        head->enabled=enabled;
        head->front=previous;
        return GF4_ESTATE;
    }
    return 0;
}
static int flip(struct gf4_ctx *c0,u8 h,const struct gf3_surface *s,bool sync,u32 dl) { (void)s; (void)sync; (void)dl; c0->hold[h].pending=1; c0->hold[h].base_verified=1; c0->hold[h].after=ticks; return 0; }
#define CHECK(x,n) do { if (!(x)) return n; } while (0)
static int test(void)
{
    struct gf_v2 *g=&gf_v2_inst; struct gfx2_surf s={0}, alias={0}; GFX2_ModeInfo m={0}; u32 retired, colors[2]={0x123456,0xabcdef};
    ops.ctx=&c; ops.set_mode=set_mode; ops.flip=flip; c.ch=&ch; ch.f=&foundation; c.state=&state; c.routes=&route; c.nroutes=1; route.head_mask=3;
    state.head[0].enabled=1; state.head[0].front=(struct gf3_surface){.off=3,.fmt=GF3_INDEX8,.reservation_id=8,.generation=9}; state.head[0].mode.id=17; state.head[0].palette[30]=91;
    s.pool=alias.pool=GFX2_POOL_VRAM;
    s.sid=7; s.fmt=GFX2_FMT_RGB565; s.gpu_off=10; s.priv[0]=11; s.priv[1]=12; m.id=19;
    CHECK(!gf_v2_mode_set(g,0,1,&m,&s) && g->home.valid && g->home.mode_id==17 && g->home.front.off==3 && g->home.pal[30]==91 && saved_off==10 && saved_id==11 && saved_gen==12,1);
    alias.flags=GFX2_SF_ALIAS; CHECK(!gf_v2_mode_set(g,0,1,&m,&alias) && !g->home.valid && mode_id==17 && saved_off==3 && palette[30]==91,2);
    fail_mode=1; CHECK(gf_v2_mode_set(g,0,1,&m,&s)==-9 && !g->home.valid,3); fail_mode=0;
    CHECK(!gf_v2_mode_set(g,0,1,&m,&s),4); pal_calls=0;
    g->node[0].value=(struct gf_vram_reservation){.owner=&s,.reservation_id=11,.generation=12};
    CHECK(gf_v2_palette(g,10,2,colors)==OS32_ERR_NOSYS && !pal_calls && !g->pal_set,7);
    CHECK(!gf_v2_apply_palette(g,10,2,colors) && !pal_calls && g->pal_set,8);
    const u8 expected[]={0x12,0x34,0x56,0xab,0xcd,0xef};
    for (unsigned i=0;i<sizeof(expected);++i) {
        CHECK(g->pal[30+i]==expected[i],8);
        g->pal[30+i]=0;
    }
    g->pal_set=0;
    pal_calls=0;
    struct gfx2_surf other=s;
    other.fmt=GFX2_FMT_INDEX8;
    CHECK(!gf_v2_mode_set(g,1,1,&m,&other),4);
    CHECK(!gf_v2_palette(g,10,2,colors) && pal_calls==1 && g->pal[30]==0x12 && g->pal[35]==0xef,4);
    pal_calls=0;
    s.fmt=GFX2_FMT_INDEX8; CHECK(!gf_v2_mode_set(g,0,1,&m,&s) && pal_calls==1 && palette[30]==0x12 && palette[35]==0xef,5);
    const u32 swapped[]={0xabcdef,0x123456};
    CHECK(!gf_v2_palette(g,10,2,swapped),5);
    for (unsigned h=0;h<2;++h)
        for (unsigned i=0;i<6;++i) CHECK(lut[h][30+i]==expected[(i+3)%6],5);
    CHECK(!gf_v2_palette(g,10,2,colors),5);
    pal_calls=0; fail_lut=1;
    u32 changed=0x010203;
    CHECK(gf_v2_palette(g,10,1,&changed)==OS32_ERR_IO && pal_calls==2 &&
          g->pal[30]==0x12 && palette[30]==1,5);
    fail_lut=0;
    CHECK(gf_v2_mode_set(g,0,1,&m,&s)==OS32_ERR_IO,5);
    CHECK(gf_v2_mode_set(g,0,1,&m,&alias)==OS32_ERR_IO,5);
    fail_lut=-1;
    CHECK(!gf_v2_mode_set(g,0,1,&m,&alias) && palette[30]==0x12 && g->pal_set,5);
    g->lost=1; start_rc=OS32_ERR_IO; mode_id=17;
    CHECK(gf_v2_mode_set(g,0,1,&m,&s)==OS32_ERR_IO && g->lost && mode_id==17,6);
    start_rc=0;
    CHECK(!gf_v2_mode_set(g,0,1,&m,&s) && !g->lost && mode_id==m.id,6);
    return 0;
}
void _start(void) { int rc=test(); __asm__ volatile("int $0x80" : : "a"(1),"b"(rc)); __builtin_unreachable(); }
