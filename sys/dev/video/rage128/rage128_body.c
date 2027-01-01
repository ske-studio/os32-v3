#include "kstring.h"
#include "r128_disp.h"
#include "r128.h"
#include "kprintf.h"

const struct rage128_context *r128;

/* STUB(rage-cold): ファームウェアの画面が無いカードを断らずに始める */
int rage128_module_init(GfxBackend *out, const struct rage128_context *ctx)
{
    r128_snapshot(ctx);
    const char *missing = NULL;
    if (!ctx->clut) missing = "clut";
    else if (!ctx->output_match || !ctx->of_width || !ctx->of_height || (ctx->of_width & 31) ||
             ctx->of_width > 65535 || ctx->of_height > 65535 ||
             ctx->of_height > ctx->window_bytes / ctx->of_width)
        missing = "usable OF mode";
    if (missing) {
        kprintf(KLOG_ATTR, "[rage128] no %s -> of_fb\n", missing);
        return 1;
    }
    r128 = ctx;
    kmemcpy(out, &r128_v1, sizeof(*out));
    if (r128_mode_build(out)) {
        kprintf(KLOG_ATTR, "[rage128] no OF row -> of_fb\n");
        return 1;
    }
    if (!r128_edid_load())
        r128_edid_filter((GfxMode *)out->modes, out->mode_count, out->default_mode);
    r128_mode_boot(out);
    out->native_provider = ctx->backend;
    return 0;
}

const struct {
    u32 version;
    int (*initialize)(GfxBackend *, const struct rage128_context *);
} rage128_module_ops = {RAGE128_MODULE_OPS_VERSION, rage128_module_init};
