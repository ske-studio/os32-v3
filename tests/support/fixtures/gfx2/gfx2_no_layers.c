/* Standalone lock fixtures have no layer binding. */
#include "gfx2_int.h"
#include "layer_private.h"

int layer_direct_add(struct layer_direct *d, struct gfx2_surf *s,
                     const struct gfx2_rect *r, u32 access) { return 0; }
int layer_direct_begin(struct layer_direct *d, u32 dl) { __builtin_trap(); }
int layer_direct_finish(struct layer_direct *d, int rc, u32 f, u32 dl) { __builtin_trap(); }
__attribute__((weak)) void *kmemcpy(void *dst, const void *src, u32 n) { __builtin_trap(); }
