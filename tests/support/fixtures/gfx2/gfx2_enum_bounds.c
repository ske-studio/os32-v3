#define FIXTURE_KIND_TRIDENT 5
#include "gfx2_int.h"

/* These packed endpoints have no native DRAW. */
struct gfx2_surf *gfx2_find_alias(u32 adapter, u32 head, u32 role)
{ __builtin_trap(); }
const GfxBackendV2 gfx2_lost_be = {0};
#include "kstring.h"
#include "display_provider.h"
static struct gfx2_adapter a;
static GfxBackend v1;
static GfxMode modes[] = {{640, 480, 1, 8, 0, 0, 640}, {800, 600, 1, 8, 7, 0, 800},
                          {640, 480, GFX2_FMT_RGB565, 8, 8, 0, 1280}};
struct gfx2_adapter *gfx2_adapter_get(u32 i) { return i == 0 ? &a : 0; }
static int head(void *c, u32 h, GFX2_HeadInfo *o) { (void)c; (void)h; *o = (GFX2_HeadInfo){.attached=1, .connector_mask=2}; return 0; }
static u32 blocks, conn_calls, edid_calls;
static int conn_rc, edid_rc;
static int conn(void *ctx, u32 h, GFX2_ConnectorInfo *out)
{
    conn_calls++;
    *out = (GFX2_ConnectorInfo){.edid_blocks = blocks};
    return conn_rc;
}
static int calls;
static int mode(void *c, u32 h, u32 f, u32 i, GFX2_ModeInfo *o) { (void)c; calls++; return gfx2_v1_enum_mode(&v1,h,f,i,o); }
static int edid(void *ctx, u32 h, u32 block, u8 *out)
{
    edid_calls++;
    kmemset(out, 0x5a + block, 128);
    return edid_rc;
}

static int edid_case(u32 connector, u32 block, int expected, u32 queries, u32 reads)
{
    u8 out[128];
    kmemset(out, 0xa5, sizeof(out));
    conn_calls = edid_calls = 0;
    if (gfx2_connector_edid(0, connector, block, out) != expected ||
        conn_calls != queries || edid_calls != reads) return 13;
    for (unsigned i = 0; i < sizeof(out); i++)
        if (out[i] != (expected ? 0xa5 : 0x5a + block)) return 13;
    return 0;
}

static int check_edid(void)
{
    if (edid_case(0, 0, OS32_ERR_NOSYS, 1, 0) ||
        edid_case(0, 1, OS32_ERR_INVAL, 1, 0) ||
        edid_case(0, 255, OS32_ERR_INVAL, 1, 0) ||
        edid_case(1, 0, OS32_ERR_INVAL, 0, 0) ||
        edid_case(0, 256, OS32_ERR_INVAL, 0, 0)) return 13;
    conn_rc = OS32_ERR_IO;
    if (edid_case(0, 0, OS32_ERR_IO, 1, 0) ||
        edid_case(0, 256, OS32_ERR_INVAL, 0, 0)) return 13;
    conn_rc = 0;
    blocks = 2;
    if (edid_case(0, 256, OS32_ERR_INVAL, 0, 0) ||
        edid_case(0, 1, 0, 1, 1) || edid_case(0, 2, OS32_ERR_INVAL, 1, 0)) return 13;
    edid_rc = OS32_ERR_IO;
    return edid_case(0, 1, OS32_ERR_IO, 1, 1);
}
static const GfxBackendV2 be = {.enum_head=head, .enum_conn=conn, .enum_mode=mode, .edid=edid};

static int native_mode(void *ctx, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *out)
{
    if (ctx != &v1 || head || fmt || i > 1) return OS32_ERR_INVAL;
    *out = (GFX2_ModeInfo){.id=i + 1, .w=640, .h=i ? 200 : 400};
    return 0;
}

static int check_native_modes(void)
{
    static const struct native_ops ops = {.native_mode=native_mode};
    GFX2_HeadInfo h;
    if (gfx2_mode_count(0, 0, 0) != OS32_ERR_INVAL ||
        gfx2_head_info(0, 0, &h) || (h.fmt_scanout & 1u)) return 10;
    v1.native_ops = &ops;
    v1.native_provider = &v1;
    GFX2_ModeInfo m;
    calls = 0;
    if (gfx2_mode_count(0, 0, 0) != 2 ||
        gfx2_mode_get(0, 0, 0, 0, &m) || m.id != 1 || m.w != 640 || m.h != 400 || m.fmt ||
        gfx2_mode_get(0, 0, 0, 1, &m) || m.id != 2 || m.w != 640 || m.h != 200 || m.fmt ||
        gfx2_mode_find(&a, 0, 2, &m) || m.id != 2 || m.h != 200 || calls) return 10;
    unsigned char *bytes = (unsigned char *)&m;
    kmemset(&m, 0xa5, sizeof(m));
    if (gfx2_mode_get(0, 0, 0, 2, &m) != OS32_ERR_INVAL) return 11;
    for (u32 i = 0; i < sizeof(m); i++)
        if (bytes[i] != 0xa5) return 11;
    if (gfx2_head_info(0, 0, &h) || !(h.fmt_scanout & 1u)) return 12;
    return 0;
}

int main(void)
{
    GFX2_ModeInfo m = {0}; GFX2_HeadInfo h = {0}; GFX2_ConnectorInfo c = {0};
    a.v1=&v1; a.be=&be; a.heads=1; a.caps.connectors=1;
    v1.modes=modes; v1.mode_count=3; v1.selected_mode=&modes[0];
    if (gfx2_mode_count(0,0,1)!=2 || gfx2_mode_get(0,0,1,1,&m) || m.id!=7) return 1;
    m.id=123; calls=0;
    if (gfx2_mode_get(0,0,1,2,&m)!=OS32_ERR_INVAL || m.id!=123 || calls!=3) return 2;
    h.head=123;
    if (gfx2_head_info(0,1,&h)!=OS32_ERR_INVAL || h.head!=123) return 3;
    if (gfx2_head_info(0,0,&h) || !h.attached || h.connector_mask!=2) return 6;
    a.head[0].conn_mask=4; /* State written by gfx2_mode_set. */
    if (gfx2_head_info(0,0,&h) || h.connector_mask!=4) return 7;
    struct gfx_provider provider = {.connector_type=GFX2_CONN_PC98_ANALOG};
    a.provider=&provider;
    a.kind=FIXTURE_KIND_TRIDENT;
    if (gfx2_v1_enum_conn(&v1,0,&c) || c.type!=GFX2_CONN_PC98_ANALOG || c.status!=GFX2_CONN_ON) return 4;
    GfxBackend unregistered = {0};
    if (gfx2_v1_enum_conn(&unregistered,0,&c) || c.type || c.status!=GFX2_CONN_ON) return 4;
    provider.connector_type=GFX2_CONN_VGA;
    if (gfx2_v1_enum_conn(&v1,0,&c) || c.type!=GFX2_CONN_VGA) return 5;
    for (u32 kind=1; kind<=6; kind++) {
        static const char *const names[]={"", "pc98", "pegc", "cirrus", "geforce", "trident", "of_fb"};
        GFX2_AdapterInfo info;
        a.kind=kind;
        provider.driver=names[7-kind];
        if (gfx2_adapter_info(0, &info) || info.backend_kind!=kind ||
            kstrcmp(info.driver, names[7-kind])) return 8;
    }
    if (gfx2_mode_get(0, 0, GFX2_FMT_RGB565, 0, &m) || m.id != 8 ||
        gfx2_v1_enum_head(&v1, 0, &h) || h.w != 640 || h.h != 480 ||
        h.fmt_scanout != ((1u << GFX2_FMT_INDEX8) | (1u << GFX2_FMT_RGB565))) return 9;
    if (c.range_src!=GFX2_RANGE_DEVICE || m.conn_mask!=1 || m.refresh_mhz) return 14;
    modes[0].pixclk_khz=25175;
    modes[0].htotal=800; modes[0].vtotal=525;
    if (gfx2_mode_get(0,0,1,0,&m) || m.refresh_mhz!=59940 || m.hsync_khz10!=314) return 14;
    modes[0].height=400; modes[0].vtotal=449;
    if (gfx2_mode_get(0,0,1,0,&m) || m.refresh_mhz!=70086 ||
        m.htotal!=800 || m.vtotal!=449 || m.pixclk_khz!=25175) return 14;
    if (check_edid()) return 13;
    return check_native_modes();
}
void _start(void) { int rc=main(); __asm__ volatile("int $0x80" : : "a"(1), "b"(rc)); __builtin_unreachable(); }
