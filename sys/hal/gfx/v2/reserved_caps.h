#ifndef GFX2_RESERVED_CAPS_H
#define GFX2_RESERVED_CAPS_H

#include "types.h"
#include "os32_gfx2.h"

struct gfx_provider;
void gfx2_reserved_caps(const struct gfx_provider *provider, u32 code, GFX2_ExtCaps *out);

#endif
