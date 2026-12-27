#include "../fail.h"
#include "sys/dev/video/geforce/gf_v2.h"
#include "sys/dev/video/geforce/geforce_module.h"
#include "sys/dev/video/geforce/display/api.h"
static struct gf_v2 g;
static struct gf2_chan ch;
static struct gf_foundation foundation;
static struct gf3_ctx accel;
static struct gf4_ctx display;
static struct gf4_test_ops ops;
static const struct gf4_test_ops *slot = &ops;
static GeforceModuleContext context;
const GeforceModuleContext *geforce_context = &context;
static int emits;
static int seq, ranges, garts, failures, wait_rc, off, waits;
static int clock_now(void *opaque, u32 *out) { (void)opaque; *out = 42; return 0; }
int gf2_kick(struct gf2_chan *c) { (void)c; return 0; }
int gf2_fence_poll(struct gf2_chan *c, struct gf2_fence f, int *done)
{ (void)c; (void)f; *done = 1; return 0; }
int gf2_fault_check(struct gf2_chan *c) { (void)c; return 0; }
int gf2_fence_emit(struct gf2_chan *c, struct gf2_fence *f, u32 dl) { (void)c; (void)f; (void)dl; emits++; return 0; }
int gf2_fence_wait(struct gf2_chan *c, struct gf2_fence f, u32 dl) { (void)c; (void)f; (void)dl; waits++; return waits==2 ? wait_rc : 0; }
void gf3_range_query_set(struct gf3_ctx *c, gf3_range_fn fn, void *a) { (void)c; (void)fn; (void)a; ranges = ++seq; }
static i32 failed(void *owner, i32 rc, u32 dl) { (void)owner; (void)rc; (void)dl; failures++; if (off) ch.state = GF2_OFF; return 0; }
struct gf_v2 gf_v2_inst;
static struct gf4_state displays;
static const GfxBackendV2 backend = {.mode_set=gf_v2_mode_set,.stop=gf_v2_stop};
static int test(void)
{
    static const struct gf4_links links = {.failed=failed};
    context.display_out=&slot;ops.ctx=&display;display.state=&displays;
    display.ready=display.accepting=1;display.ch=&ch;display.accel=&accel;display.links=&links;
    ch.f=&foundation;ch.state=GF2_RUN;ch.epoch=2;accel.ready=1;accel.epoch=2;
    foundation.mapped=true; foundation.io.timing.clock_us=clock_now;
    for (u32 epoch=1; epoch<=2; epoch++) for (int fail=0;fail<=1;fail++) {
        g=(struct gf_v2){.lost=1,.ch=&ch,.epoch=epoch};
        waits=emits=0;wait_rc=fail ? GF2_ETIME : 0;
        struct gfx2_adapter a={.gen=7,.state=GFX2_AD_LOST,.be=&backend,.ctx=&g};
        struct gfx2_surf scan={.pool=GFX2_POOL_VRAM};GFX2_ModeInfo m={.id=1};
        int rc=gfx2_mode_apply(&a,0,1,&m,&scan);
        if (rc!=OS32_ERR_IO || a.gen!=7 || emits!=2 || waits!=2 ||
            a.state!=(fail ? GFX2_AD_LOST_HELD : GFX2_AD_LOST)) FAIL("gf recover");
    }
    return 0;
}
void _start(void) {int rc=test();__asm__ volatile("int $0x80"::"a"(1),"b"(rc));__builtin_unreachable();}
void *memset(void *p,int v,unsigned n){unsigned char *q=p;while(n--)*q++=v;return p;}
u32 gf_v2_route_index(const struct gf4_ctx *c,const struct gf4_route *r){__builtin_trap();}
i32 gf4_palette_set(struct gf4_ctx *c,u8 h,u32 f,u32 n,const u8 *p){__builtin_trap();}
void kprintf(u8 attr,const char *fmt,...){}
int gf2_fifo_pause(struct gf2_chan *c){return 0;}
void gf2_fifo_resume(struct gf2_chan *c){}
int gf2_ramht_add(struct gf2_chan *c,u32 h,u8 e,u32 o,u32 *cookie){__builtin_trap();}
#include "gf_modeset_endpoint.h"
