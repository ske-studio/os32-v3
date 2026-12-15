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
int gf_production_prepare(struct gf_production *p, const struct gf_production_resources *r,
                          int (*route)(void *), void *opaque)
{
    p->prepared = true;
    return 0;
}
int gf_production_identity(struct gf_production *p) { return 0; }
int gf_production_decode_safe(struct gf_production *p) { return 0; }
int gf_production_quiesce(struct gf_production *p) { return 0; }
int gf_production_point(void *p) { return 0; }
int gf_production_mapped(struct gf_production *p) { pc98_host_exit(3); }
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
        if (geforce_module_init(&gfx_backend_geforce, &init)) pc98_host_exit(1);
    }
    struct gfx_provider provider = {.v1=&gfx_backend_geforce, .kind=gf ? GFX2_KIND_GEFORCE : 1, .software_ops=&gfx2_v1_shim};
    if (gfx2_adapter_register(&provider, GFX2_AF_ACTIVE)) pc98_host_exit(2);
    struct gfx2_adapter *a = gfx2_active();
    if (!a || a->v1 != provider.v1) pc98_host_exit(2);
    if (gf && a->v1->video_hw != &gf_video_hw_ops) pc98_host_exit(4);
    if (a->v1->video_pci_id != PCI_ID) pc98_host_exit(5);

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
