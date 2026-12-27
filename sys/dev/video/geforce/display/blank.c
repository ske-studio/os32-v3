#include "../internal.h"
#include "api.h"

int gf_display_blank(struct gf_display_context *ctx, int blank)
{
    if (!ctx || (blank != 0 && blank != 1)) return OS32_ERR_INVAL;
    #ifdef GF_PRODUCTION_MODULE
    if (ctx->display4) {
        u32 now;
        if (!ctx->io.timing.clock_us || ctx->io.timing.clock_us(ctx->io.opaque, &now))
            return GF2_EIO;
        int rc = gf4_blank_set(ctx->display4, 0, (bool)blank, now + GF3_TIMEOUT_US);
        if (!rc) ctx->blank = (bool)blank;
        return rc;
    }
    #endif
    return -1;
}
