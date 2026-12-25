/* Standalone lock fixtures have no layer binding. */
#include "gfx2_int.h"
#include "layer_private.h"

int layer_raw_busy(struct gfx2_adapter *a, const struct gfx2_surf *s) { return 0; }
__attribute__((weak)) void *kmemcpy(void *dst, const void *src, u32 n) { __builtin_trap(); }
