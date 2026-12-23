#include "sys/dev/video/geforce/gf_v2.h"
#include "sys/dev/video/geforce/display/api.h"
static struct gf4_state state;
static struct gf4_route routes[3];
static struct gf4_ctx c;
static struct gf4_test_ops ops;
static int fail;
const struct gf4_test_ops *gf_v2_disp(void) { return &ops; }
int gf_v2_deadline(struct gf2_chan *ch, u32 us, u32 *dl) { (void)ch; (void)us; *dl=1; return 0; }
int gf_v2_rc(int rc) { return rc; }
int gf4_ddc_probe(struct gf4_ctx *ctx, u8 bus, u32 dl) { (void)ctx; (void)bus; (void)dl; return fail; }
static int read_edid(struct gf4_ctx *ctx, u8 bus, u8 block, u8 *b, u32 dl)
{
    u32 i; (void)ctx; (void)bus; (void)block; (void)dl;
    if (fail) return GF4_EDDC;
    for (i=0;i<128;i++) b[i]=0;
    for (i=1;i<7;i++) b[i]=255;
    b[20]=128; b[126]=2;
    if (bus) {
        b[57]=0xfd; b[59]=56; b[60]=76;
        b[61]=30; b[62]=bus==1 ? 81 : 95;
        b[63]=bus==1 ? 11 : 0;
    }
    for (i=0;i<127;i++) b[127]-=b[i];
    return 0;
}
#define CHECK(x,n) do { if (!(x)) return n; } while (0)
#include "sys/dev/video/geforce/internal.h"
void kprintf(u8 attr,const char *fmt,...) {}
int gf4_ddc_read(struct gf4_ctx *ctx,u8 bus,u8 block,u8 out[128],u32 dl) { return 0; }
i32 gf4_pll_calc(const struct gf4_mode *m,const struct gf4_route *r,
                 const struct gfinit_mode_saved *s,const struct gfinit_pll_limits *l,
                 struct gfinit_mode *out) { return 0; }
static int clock_us(void *p,u32 *now) { *now=0; return 0; }
static i32 port(void *p,u8 bus,struct gf4_i2c_port *out) { return 0; }
static int scenario;
static i32 timings(const u8 block[128],u32 n,struct gf4_edid_state *e)
{
    e->base_valid=true;
    if (scenario==1) {
        e->range_valid=true;
        e->min_v_hz=75;
    } else if (scenario==2) {
        for (unsigned i=0;i<32;i++)
            e->timing[e->ntiming++]=(struct gf4_timing){40000+i,800,840,968,1056,600,601,605,628,0};
    }
    return 0;
}
static int defaults(void)
{
    static struct gf_foundation f;
    static struct gf2_chan ch;
    static struct gf4_links links={.i2c_port=port};
    static struct gf4_data_ops data={.version=GF4_DATA_VERSION,.size=sizeof(data),
        .edid_modes=timings,.range_modes=gf4_range_modes};
    static struct gfx_monitor_range limits={30,81,60,75,110000};
    f.io.timing.clock_us=clock_us;
    ch.f=&f; ch.B=16777216;
    c.ch=&ch; c.links=&links; c.data=&data; c.next_mode_id=1; c.limits_valid[0]=true;
    c.declared=&limits; c.nroutes=2;
    state.version=GF4_STATE_VERSION; state.size=sizeof(state);
    routes[1].i2c_index=0;
    for (scenario=0;scenario<4;scenario++) {
        fail=scenario==0;
        CHECK(!gf4_detect(&c,0),12);
        unsigned seen=0;
        for (unsigned i=0;i<state.nmodes;i++) {
            struct gf4_mode *m=&state.modes[i];
            if (m->t.hd==640 && m->t.vd==480 && m->t.khz==25175)
                seen|=1u<<m->fmt;
        }
        CHECK(seen==((1u<<GF3_INDEX8)|(1u<<GF3_RGB565)|(1u<<GF3_XRGB8888)),13);
        if (scenario==2) CHECK(state.nmodes==96 && state.edid.truncated,14);
        else if (scenario) CHECK(state.nmodes==3,15);
        else {
            GFX2_ModeInfo m;
            GFX2_ConnectorInfo a,b;
            CHECK(state.nmodes>3 && !gf_v2_enum_mode(0,0,1,0,&m) && m.conn_mask==1,16);
            CHECK(!gf_v2_enum_conn(0,0,&a) && !gf_v2_enum_conn(0,1,&b) &&
                  a.range_src==GFX2_RANGE_DECLARED && !b.range_src &&
                  a.preferred_mode_id==m.id && b.preferred_mode_id!=m.id,17);
        }
    }
    return 0;
}
static int test(void)
{
    GFX2_ConnectorInfo a,b; GFX2_ModeInfo m; GFX2_HeadInfo h;
    static const struct gf4_data_ops data={.version=GF4_DATA_VERSION,.size=sizeof(data),.edid_range=gf4_edid_range};
    c.data=&data;
    ops.ctx=&c; ops.ddc_read=read_edid; c.state=&state; c.routes=routes; c.nroutes=3;
    routes[0]=(struct gf4_route){.connector=4,.type=GF4_ANALOG,.head_mask=1};
    routes[1]=(struct gf4_route){.connector=4,.type=GF4_TMDS,.head_mask=1};
    routes[2]=(struct gf4_route){.connector=5,.type=GF4_TV,.head_mask=2};
    CHECK(!gf_v2_enum_conn(0,0,&a) && !gf_v2_enum_conn(0,1,&b),1);
    CHECK(a.type==GFX2_CONN_DVI_I && b.type==GFX2_CONN_DVI_I && a.status==GFX2_CONN_OFF && b.status==GFX2_CONN_ON && b.edid_blocks==3 && !b.clone_mask,2);
    CHECK(b.range_src==GFX2_RANGE_EDID && !b.h_min_khz && !b.v_max_hz && !b.pixclk_max_khz,9);
    fail=1; CHECK(!gf_v2_enum_conn(0,0,&a) && !gf_v2_enum_conn(0,1,&b) && a.status==GFX2_CONN_UNKNOWN && b.status==GFX2_CONN_UNKNOWN && b.edid_blocks==3,3);
    u8 block[128]={0x95};
    for (int i=0;i<2;++i) {
        CHECK(!gf_v2_enum_conn(0,1,&b) && b.edid_blocks==3,3);
        CHECK(gf_v2_edid(0,1,1,block)==OS32_ERR_IO && block[0]==0x95,3);
    }
    routes[1].i2c_index++;
    CHECK(!gf_v2_enum_conn(0,1,&b) && !b.edid_blocks,3);
    c.tv_sense_valid=1; c.tv_pin_mask=1; c.tv_subconnector=2;
    CHECK(!gf_v2_enum_conn(0,2,&a) && a.type==GFX2_CONN_TV_SVIDEO && a.status==GFX2_CONN_ON,4);
    state.nmodes=2; state.mode_connector[0]=4; state.mode_connector[1]=5;
    state.modes[0]=(struct gf4_mode){.id=7,.fmt=GF3_INDEX8,.t={.khz=25175,.hd=640,.vd=480,.ht=800,.vt=525}};
    state.modes[1]=state.modes[0]; state.modes[1].id=8;
    CHECK(!gf_v2_enum_mode(0,0,1,0,&m) && m.id==7 && m.refresh_mhz==59940,5);
    CHECK(m.conn_mask==3,11);
    m.id=123; CHECK(gf_v2_enum_mode(0,0,1,1,&m)==OS32_ERR_INVAL && m.id==123,6);
    CHECK(!gf_v2_enum_mode(0,1,1,0,&m) && m.id==8,7);
    CHECK(m.conn_mask==4,11);
    CHECK(!gf_v2_enum_head(0,0,&h) && h.max_w==4096 && !h.attached,8);
    fail=0;
    routes[2].type=GF4_TMDS;
    routes[2].i2c_index=2;
    CHECK(!gf_v2_enum_conn(0,1,&a) && !gf_v2_enum_conn(0,2,&b),10);
    CHECK(a.range_src==GFX2_RANGE_EDID && a.h_min_khz==30 && a.h_max_khz==81 &&
          a.v_min_hz==56 && a.v_max_hz==76 && a.pixclk_max_khz==110000 &&
          b.range_src==GFX2_RANGE_EDID && b.h_max_khz==95 && !b.pixclk_max_khz,10);
    fail=1;
    CHECK(!gf_v2_enum_conn(0,1,&a) && a.h_max_khz==81,10);
    return defaults();
}
void _start(void) { int rc=test(); __asm__ volatile("int $0x80" : : "a"(1),"b"(rc)); __builtin_unreachable(); }
