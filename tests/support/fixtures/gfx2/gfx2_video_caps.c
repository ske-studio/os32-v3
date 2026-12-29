/* Reuse the route fixture's display and FIFO models, with real module init. */
#define VIDEO_CAPS_TEST
#define ROUTE_CASE 0
#include "gfx2_gf_route.c"
#include "sys/dev/video/geforce/production.h"
#include "sys/dev/video/geforce/accel_service.h"
#include "sys/dev/video/geforce/gf1_test.h"
#include "video.h"

int geforce_module_init(GfxBackend *, const GeforceModuleContext *);
struct gf1_test_ops gf1_module_ops;
#include "sys/dev/pci/pci.h"
#define GF_PRODUCTION_MODULE
#include "sys/dev/video/geforce/diag/recover_gf_locate.c"
#include "endian_dma.h"
#include "first_access.inc"

const struct gf_display_owner gf_production_owner;
const struct gf_instmem_map_ops gf_production_instmem_map_ops;
const struct video_ops gf_video_ops;
static int step;
static void event(int expected)
{
    if (!step) pc98_host_exit(11);
    if (step++ != expected) pc98_host_exit(12);
}
int gf_production_mapped(struct gf_production *p) { event(1); return 0; }
u16 pci_cfg_read16(u32 b,u32 d,u32 f,u32 reg)
{
    event(2);
    if (d != 9 || reg != PCI_CFG_COMMAND) pc98_host_exit(12);
    return RECOVER_COMMAND_STOP | PCI_CMD_BUS_MASTER;
}
int pci_cfg_write16(u32 b,u32 d,u32 f,u32 reg,u16 value)
{
    event(3);
    return d != 9 || reg != PCI_CFG_COMMAND || value != RECOVER_COMMAND_STOP;
}
int gf_production_mmio(struct gf_production *p,u32 bar,u32 off,u32 width,bool write,u32 *v)
{
    event(4);
    *v = 123;
    return bar || off != RECOVER_PMC_ENABLE || write || width != 4;
}
int gf_production_quiesce(struct gf_production *p) { event(5); return 0; }
static int stop_wc(void) { event(6); return 0; }
int gf_production_decode_safe(struct gf_production *p) { return 0; }
int gf_production_point(void *p) { return 0; }
int gf_production_read(void *p,u32 b,u32 o,u32 w,u32 *v) { pc98_host_exit(3); }
int gf_production_write(void *p,u32 b,u32 o,u32 w,u32 v) { pc98_host_exit(3); }
int gf_production_restore(void *p, struct gf_init_context *c) { pc98_host_exit(3); }
int gf_production_clock(void *p,u32 *v) { pc98_host_exit(3); }
int gf_production_wait(void *p,u32 us) { pc98_host_exit(3); }
i32 gf5_therm_read(struct gf5 *f, struct gf5_thermal *t) { pc98_host_exit(3); }
i32 gf5_therm_monitor_restart(struct gf5 *f) { pc98_host_exit(3); }
void gf2_test_bind_production(struct gf_foundation *f, struct gf2_chan *ch) {}
i32 gf3_service_bind(struct gf_production *p, const struct gf3_test_ops **s) { return 0; }
struct gf3_service *gf3_service_get(struct gf2_chan *ch) { return NULL; }
i32 gf3_service_owner_bind(struct gf3_service *s, const struct gf3_service_owner *o) { return 0; }
const struct gf3_service_owner *gf4_service_owner_table(void) { return NULL; }
i32 gf4_service_init(struct gf_production *p, struct gf_display_context *c) { return 0; }
i32 gf5_service_init(struct gf_production *p, struct gf4_ctx *c, const struct gf5_test_ops **s)
{ return 0; }
void gf_hook_feature5_bind(struct gf5 *f) {}

static void check(const struct gfx2_adapter *a, u32 code, int hw, int failure)
{
    GFX2_ExtCaps *out = (void *)user_ok;
    *out = (GFX2_ExtCaps){11, 22, 33, 44};
    int rc = gfx2_ext_caps(a->index, a->gen, code, out);
    if (hw < 0) {
        if (rc != OS32_ERR_INVAL || out->hw != 11 || out->now_hw != 22 ||
            out->now_sw != 33 || out->exact != 44) pc98_host_exit(8);
    } else {
        if (rc || out->hw != (u32)hw) pc98_host_exit(failure);
        u32 active = (code >> 8) != 0x104;
        if (out->now_hw || out->now_sw != active || out->exact != active) pc98_host_exit(10);
    }
}

void _start(void)
{
    static struct gf_production_resources resources;
    const struct gf1_test_ops *one;
    const struct gf3_test_ops *three;
    const struct gf4_restore_ops *restore;
    const struct gf5_test_ops *five;
    GeforceModuleContext init = context;
    init.foundation_out = &one;
    init.accel_out = &three;
    init.display_restore_out = &restore;
    init.feature5_out = &five;
    platform.resources = &resources;
    pc98_base_init();
    bool gf = PCI_ID != 0;
    bool supported = PCI_ID == 0x022110de;
    if (gf) {
        resources.identity.device = PCI_ID;
        resources.identity.bdf = 9 << 3;
        platform.bar0_va = (volatile u8 *)gf_bar0;
        platform.display_va = (volatile u8 *)gf_bar1;
        resources.bars[0].base = (u32)gf_bar0;
        resources.bars[1].base = (u32)gf_bar1;
        platform.wc_stop = stop_wc;
        if (geforce_module_init(&gfx_backend_geforce, &init)) pc98_host_exit(1);
    }
    struct gfx_provider provider = {.v1=&gfx_backend_geforce, .kind=gf ? LEDGER_SF_GEFORCE : 1, .software_ops=&gfx2_v1_shim};
    if (gfx2_adapter_register(&provider, GFX2_AF_ACTIVE)) pc98_host_exit(2);
    struct gfx2_adapter *a = gfx2_active();
    if (!a || a->v1 != provider.v1) pc98_host_exit(2);
    if (gf && a->v1->video_hw != &gf_video_hw_ops) pc98_host_exit(4);
    if (a->v1->video_pci_id != PCI_ID) pc98_host_exit(5);

    if (gf) {
        struct gf_production *p = platform.opaque;
        if (step || p->prepared != 1) pc98_host_exit(11);
        step = 1;
        if (!gfx_backend_geforce.probe() || !gfx_backend_geforce.probe() ||
            p->prepared != 2 || p->foundation.expected_pmc != 123 ||
            platform.stop() || step != 7) pc98_host_exit(12);
    }
    /* S-R-2, independent wire numbers. Only uncorrected overlay combinations are valid. */
    static const u32 hw_codes[] = {0x10210,0x10220,0x10250,0x10311,0x10312,
                                   0x10321,0x10322,0x10352,0x10353};
    for (u32 code = 0x10000; code < 0x12000; ++code) {
        u32 op = (code >> 8) & 15, fmt = (code >> 4) & 15, k = code & 15;
        bool valid = fmt >= 1 && fmt <= 5 &&
            ((op == 1 && !k && code < 0x11000) || (op == 2 && !k) ||
             ((op == 3 || (op == 4 && code < 0x11000)) && k >= 1 && k <= 3));
        int hw = valid ? 0 : -1;
        for (u32 i = 0; i < 9; ++i)
            if (supported && code == hw_codes[i]) hw = 1;
        check(a, code, hw, gf ? 6 : 9);
    }
    check(a, 3, 0, gf ? 7 : 9);
    check(a, 7, supported, 7);
    pc98_host_exit(0);
}
