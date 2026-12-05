#ifndef GFX2_EXTENDED_H
#define GFX2_EXTENDED_H
#include "redir_access.h"
#include "os32_gfx2.h"

struct gfx2_ext_caller { struct caller_access access; };
struct gfx2_adapter;
typedef int (*gfx2_ext_command)(const struct gfx2_ext_caller *, struct gfx2_adapter *,
                                const GFX2_ExtHeader *, const void *);
typedef int (*gfx2_ext_query)(const struct gfx2_ext_caller *, struct gfx2_adapter *,
                              u32, GFX2_ExtCaps *);
int gfx2_ext_copy(const struct gfx2_ext_caller *, const void *original,
                  u32 offset, void *dst, u32 len);
int gfx2_extended_for(const struct gfx2_ext_caller *, u32, u32, const GFX2_ExtHeader *);
int gfx2_ext_caps_for(const struct gfx2_ext_caller *, u32, u32, u32, GFX2_ExtCaps *);
#endif
