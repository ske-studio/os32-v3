#include "reserved_caps.h"

void gfx2_reserved_caps(const struct gfx_provider *provider, u32 code, GFX2_ExtCaps *out)
{
    (void)provider;
    (void)code;
    *out = (GFX2_ExtCaps){0};
}
