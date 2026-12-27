/* Use the GeForce provider's registered caps without a channel or MMIO. */
#include "sys/dev/video/geforce/gf_v2_ops.c"

const GeforceModuleContext *geforce_context;
const struct gf4_test_ops *gf_v2_disp(void) { return 0; }

int pixel_gf_caps(void *ctx, GFX2_Caps *out)
{
    return gf_backend_v2.caps(gf_backend_v2.ctx, out);
}
