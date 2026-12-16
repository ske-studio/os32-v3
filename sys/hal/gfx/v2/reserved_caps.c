#include "reserved_caps.h"
#include "display_provider.h"

void gfx2_reserved_caps(const struct gfx_provider *provider, u32 code, GFX2_ExtCaps *out)
{
    u32 hw = code == GFX2_EXT_TILED_SURFACE ? provider->tiled_surface_hw
             : (provider->reserved_3d_hw >> (code - GFX2_EXT_3D_DRAW)) & 1u;
    *out = (GFX2_ExtCaps){ .hw = hw };
}
