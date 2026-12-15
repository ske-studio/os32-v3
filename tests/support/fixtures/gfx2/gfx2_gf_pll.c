#include "sys/dev/video/geforce/display/api.h"
#include "sys/dev/video/geforce/foundation.h"
#include "sys/dev/video/geforce/internal.h"
#include "expected_red.h"
#include "kprintf.h"

enum { FP_TG = 0x680848, CR_INDEX = 0x6013d4, CR_OWNER = 0x44, SAVED_OWNER = 3 };
enum path { LEAF, ISSUE, RESTORE };
static struct gf4_state state;
static struct gf_display_context legacy;
static struct gf_foundation foundation;
static struct gf2_chan channel = {.f = &foundation};
static u32 end, now, script_dl, scripts, post_reads, late_mmio, late_owner, late_tail;
static u32 drain_emit_dl, drain_wait_dl;
static unsigned pll_calls,dpms_calls;
static enum gf4_dpms first_dpms,last_dpms;
static u32 formatted_mode,formatted_front;
static int recovery_fail, lut_fault;
static u32 lut_front;
static int inject, owner_data, encoder_done;

static int clock_us(void *p, u32 *out)
{
    if (scripts && inject == 1) now = end;
    *out = now;
    return 0;
}

static int wait_us(void *p, u32 us)
{
    now += us;
    return 0;
}

static i32 script(void *p, const struct gf4_route *r, u32 khz, u32 dl)
{
    ++scripts;
    script_dl = dl;
    now = end - (inject ? 1u : 100000u);
    return 0;
}

static void record_request(void)
{
    if (now >= end) {
        if (encoder_done) ++late_tail;
        else ++late_mmio;
    }
}

static int read_reg(void *p, u32 bar, u32 reg, u32 width, u32 *value)
{
    record_request();
    if (scripts && !encoder_done && reg == FP_TG) ++post_reads;
    *value = reg == CR_INDEX + 1 ? SAVED_OWNER : 0;
    return 0;
}

static int write_reg(void *p, u32 bar, u32 reg, u32 width, u32 value)
{
    record_request();
    if (scripts && reg == CR_INDEX && value == CR_OWNER) {
        owner_data = 1;
    } else if (owner_data && reg == CR_INDEX + 1) {
        if (value == SAVED_OWNER) {
            if (now >= end) ++late_owner;
            encoder_done = 1;
        }
        owner_data = 0;
    }
    if (scripts && !encoder_done && inject == 2 && reg == FP_TG) now = end;
    return 0;
}

/* Model the analog encoder while running the product transaction. */
void __cdecl kprintf(u8 attr, const char *fmt, ...) {}
i32 gf4_route_check(struct gf4_ctx *c, const struct gf4_route *r) { return 0; }
i32 gf4_surface_check(struct gf4_ctx *c, const struct gf3_surface *s, const struct gf4_mode *m)
{
    return 0;
}
i32 gf4_timing_calc(const struct gf4_mode *m, struct gfinit_mode *image) { return 0; }
i32 gf4_format_calc(const struct gf4_mode *m, const struct gf3_surface *s, struct gfinit_mode *image)
{
    formatted_mode=m->id;
    formatted_front=s->off;
    return 0;
}
void gf4_fifo_calc(struct gfinit_mode *image) {}
i32 gf4_pll_calc(const struct gf4_mode *m, const struct gf4_route *r,
                const struct gfinit_mode_saved *s, const struct gfinit_pll_limits *limits,
                struct gfinit_mode *image)
{
    return 0;
}
i32 gf4_pllsel_calc(const struct gf4_head_image h[GF4_HEADS], u32 *out)
{
    *out=0;
    return !pll_calls++ && dpms_calls && !lut_fault ? GF4_EBUSY : 0;
}
int gf_load_state(const struct gfinit_mode *m, void *image, const struct gf_load_io *io) { return 0; }
const struct gf_mode_row gf_mode_rows[1];
int gf_load_row(struct gf_display_context *c, const struct gfinit_mode *m, u32 row)
{
    return GF4_ESTATE;
}
int gf_init_wait(struct gf_init_context *c, u32 us) { return GF4_ESTATE; }
i32 gf4_lut_load(struct gf4_ctx *c, u8 h) { return 0; }
#ifndef GF_CURSOR_LAYER_TEST
i32 gf4_cursor_apply(struct gf4_ctx *c, u8 h, bool visible) { return 0; }
#endif
i32 gf4_heads_apply(struct gf4_ctx *c, u32 heads) { return 0; }
i32 gf4_flip_complete(struct gf4_ctx *c, u8 h, u32 dl) { return GF4_ESTATE; }
i32 gf4_analog_load(struct gf4_ctx *c, const struct gf4_route *r, const struct gfinit_mode *m, u32 dl)
{
    return recovery_fail ? GF4_ESTATE : 0;
}
i32 gf4_tv_load(struct gf4_ctx *c, const struct gf4_route *r, const struct gfinit_mode *m, u32 dl)
{
    return GF4_ESTATE;
}
i32 gf4_analog_dpms(struct gf4_ctx *c, const struct gf4_route *r, enum gf4_dpms dpms, u32 dl)
{
    if (!dpms_calls++) first_dpms=dpms;
    last_dpms=dpms;
    return 0;
}
i32 gf4_tv_dpms(struct gf4_ctx *c, const struct gf4_route *r, enum gf4_dpms dpms, u32 dl)
{
    return GF4_ESTATE;
}
static i32 admission(void *owner, bool open) { return 0; }
static i32 failed_tx(void *owner, i32 rc, u32 dl) { return rc; }
int gf2_fence_emit(struct gf2_chan *ch, struct gf2_fence *out, u32 dl)
{
    drain_emit_dl = dl;
    *out = (struct gf2_fence){0};
    return 0;
}
int gf2_fence_wait(struct gf2_chan *ch, struct gf2_fence fence, u32 dl)
{
    drain_wait_dl = dl;
    return 0;
}
i32 gf_vram_views_close(struct gf2_chan *ch) { return 0; }
int gf_irq_enable(struct gf_foundation *f, bool fifo, bool graph, unsigned heads) { return 0; }
int gf_vram_match(struct gf2_chan *ch, const void *owner, u32 id, u32 gen,
                  u32 off, u32 bytes, struct gf_vram_reservation *out)
{
    return 0;
}


#include "sys/dev/video/geforce/gf_v2.h"
#include "sys/dev/video/geforce/geforce_module.h"
struct gf_v2 gf_v2_inst;
static struct gf4_test_ops ops;
static const struct gf4_test_ops *slot = &ops;
static GeforceModuleContext context = {.display_out = &slot};
const GeforceModuleContext *geforce_context = &context;

int gf_v2_gart_range(void *opaque, u32 handle, u32 off, u32 bytes) { __builtin_trap(); }
void gf3_range_query_set(struct gf3_ctx *c, gf3_range_fn fn, void *arg) { __builtin_trap(); }
int gf_v2_gart_start(struct gf_v2 *g, u32 dl) { __builtin_trap(); }
void gf_v2_fence_reset(struct gf_v2 *g) { __builtin_trap(); }
u32 gf_v2_route_index(const struct gf4_ctx *c,const struct gf4_route *r){return 0;}
i32 gf4_palette_set(struct gf4_ctx *c,u8 h,u32 f,u32 n,const u8 *v)
{
    lut_front=formatted_front;
    return GF4_EBUSY;
}
static int stops;
static unsigned published;
static int stop(void *ctx) { stops++; return 0; }
static const GfxBackendV2 backend = {.mode_set=gf_v2_mode_set, .stop=stop};
static int probe(int fault,int home,int fail_lut)
{
    static const struct gf4_links links={.admission=admission,.failed=failed_tx};
    static const struct gf4_route route={.type=GF4_ANALOG,.or_mask=1,.head_mask=1};
    static const struct gf4_mode old_mode={.id=4,.t={900,10,11,12,13,10,11,12,13}};
    static const struct gf4_mode new_mode={.id=5,.t={1000,10,11,12,13,10,11,12,13}};
    static const struct gf3_surface old_front={.off=4096,.reservation_id=3,.generation=2,.bytes=4096,.fmt=GF3_RGB565};
    static const struct gf3_surface new_front={.off=8192,.reservation_id=4,.generation=2,.bytes=4096,.fmt=GF3_RGB565};
    struct gf4_ctx ctx={.state=&state,.ch=&channel,.ready=1,.legacy=&legacy,.links=&links,.accepting=1,
                         .reusable=1,.limits_valid={1},.routes=&route,.nroutes=1};
    state=(struct gf4_state){.nmodes=2,.modes={old_mode,new_mode}};
    state.head[0]=(struct gf4_head_image){.enabled=1,.route=route,.mode=old_mode,.front=old_front,.dpms=GF4_ON};
    gf_v2_inst.home=(struct gf_v2_home){.valid=home,.mode_id=new_mode.id,.front=new_front};
    gf_v2_inst.pal_set=fail_lut;
    if (fail_lut) state.modes[1].fmt=GF3_INDEX8;
    ops.ctx=&ctx;ops.set_mode=gf4_set_mode;foundation.io.timing.clock_us=clock_us;
    foundation.io.read=read_reg; foundation.io.write=write_reg; foundation.io.timing.wait_us=wait_us;
    GFX2_ModeInfo m={.id=new_mode.id};
    struct gfx2_surf s={.fmt=fail_lut?GFX2_FMT_INDEX8:GFX2_FMT_RGB565,.flags=home?GFX2_SF_ALIAS:0,
                       .gpu_off=new_front.off,.bytes=new_front.bytes,
                       .priv={new_front.reservation_id,new_front.generation}};
    dpms_calls=pll_calls=0;recovery_fail=fault;
    formatted_mode=formatted_front=lut_front=0;
    lut_fault=fail_lut;
    struct gfx2_adapter a = {.be=&backend, .ctx=&gf_v2_inst, .gen=7};
    stops=0;
    published=0;
    int rc=gfx2_mode_apply(&a,0,1,&m,&s);
    if (published) return 1;
    const struct gf4_head_image *head=&state.head[0];
    if (!fault && (dpms_calls<2 || last_dpms!=GF4_ON || !head->enabled || head->dpms!=GF4_ON ||
                   head->mode.id!=old_mode.id || head->front.off!=old_front.off ||
                   head->front.reservation_id!=old_front.reservation_id ||
                   head->front.generation!=old_front.generation ||
                   formatted_mode!=old_mode.id || formatted_front!=old_front.off)) return 1;
    if (fail_lut)
        return lut_front!=new_front.off || a.gen!=8 || stops!=1 ||
               a.state!=GFX2_AD_LOST || ctx.recovery_rc || rc!=OS32_ERR_IO;
    return a.gen!=7+fault || stops!=fault || a.state!=(fault?GFX2_AD_LOST:GFX2_AD_OK) ||
           !dpms_calls || first_dpms!=GF4_OFF || pll_calls!=2 || !!ctx.recovery_rc!=fault ||
           rc!=(fault?OS32_ERR_IO:OS32_ERR_BUSY);
}
void _start(void)
{
    int rc=probe(0,0,0);
    rc|=probe(1,0,0);
    rc|=probe(0,1,0);
    rc|=probe(1,1,0);
    rc|=probe(0,0,1);
    __asm__ volatile("int $0x80"::"a"(1),"b"(rc));
    __builtin_unreachable();
}
#ifndef GF_CURSOR_LAYER_TEST
void *memset(void *p,int v,unsigned n){unsigned char *q=p;while(n--)*q++=v;return p;}
#endif

#define GF_MODESET_PUBLISH() (++published)
#include "gf_modeset_endpoint.h"
