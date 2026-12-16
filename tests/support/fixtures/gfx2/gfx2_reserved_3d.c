#include "reserved_caps.h"
#include "display_provider.h"
#include "gfx2_int.h"

#ifdef TEST_OF
#include "sys/dev/video/of_fb/of_fb_kind.h"
GfxBackend gfx_backend_of_fb;
#else
#include "sys/platform/pc98/video/pc98_kind.h"
#include "sys/platform/pc98/video/pegc_kind.h"
#include "sys/dev/video/cirrus/cirrus_kind.h"
#include "sys/dev/video/trident/trident_kind.h"
#include "sys/dev/video/geforce/geforce_kind.h"

GfxBackend gfx_backend_pc98, gfx_backend_pegc, gfx_backend_cirrus;
GfxBackend gfx_backend_trident, gfx_backend_geforce;
const GfxBackendV2 gfx2_v1_shim = {0};
int planar_apply_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    __builtin_trap();
}
int pc98_start_selected_mode(int legacy200, u8 *const planes[], u32 bytes)
{
    __builtin_trap();
}
int pc98_session_read_scan(u8 *pixels, u32 bytes) { __builtin_trap(); }
#endif

/* GFX_LIB2_D7_DESIGN §1.2: one tuple per provider for all twelve codes. */
static int matches(u32 kind, const char *driver, u32 hw)
{
    const struct gfx_provider *p = display_provider_by_kind(kind);
    if (!p || p->kind != kind || !p->driver) return 0;
    const char *name = p->driver;
    while (*driver && *name == *driver) {
        name++;
        driver++;
    }
    if (*name != *driver) return 0;

    static const u32 codes[] = {
        GFX2_EXT_TILED_SURFACE, GFX2_EXT_3D_DRAW, GFX2_EXT_3D_RASTER,
        GFX2_EXT_3D_VERTEX, GFX2_EXT_3D_TEXTURE, GFX2_EXT_3D_PROGRAM,
        GFX2_EXT_3D_CONSTANT, GFX2_EXT_3D_TARGET, GFX2_EXT_3D_CLEAR,
        GFX2_EXT_3D_DEPTH_STENCIL, GFX2_EXT_3D_BLEND, GFX2_EXT_3D_QUERY
    };
    for (u32 i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
        GFX2_ExtCaps caps = {2, 2, 2, 2};
        gfx2_reserved_caps(p, codes[i], &caps);
        if (caps.hw != hw || caps.now_hw || caps.now_sw || caps.exact) return 0;
    }
    return 1;
}

static int verify(void)
{
#ifdef TEST_OF
    if (!matches(GFX2_KIND_OF_FB, "of_fb", 0)) return 6;
#else
    if (!matches(GFX2_KIND_PC98, "pc98", 0)) return 1;
    if (!matches(GFX2_KIND_PEGC, "pegc", 0)) return 2;
    if (!matches(GFX2_KIND_CIRRUS, "cirrus", 0)) return 3;
    if (!matches(GFX2_KIND_TRIDENT, "trident", 0)) return 4;
    if (!matches(GFX2_KIND_GEFORCE, "geforce", 1)) return 5;
#endif
    return 0;
}

void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(verify()));
    __builtin_unreachable();
}
