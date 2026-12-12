#define GFX2_PIXEL_POOL_FIXTURE
#include "pixel_surface.h"
#include "userland/lib/gfx/v2/gx_internal.h"
#include <stdlib.h>
#include <string.h>

void gfxsync_profile(const GfxSyncCtx *ctx, char out[16]) { __builtin_trap(); }
#ifdef __PPC__
int display_provider_present_ok(void) { return 1; }
#endif

void *memcpy(void *d, const void *s, size_t n)
{
    for (size_t i=0; i<n; i++) ((u8 *)d)[i]=((const u8 *)s)[i];
    return d;
}
void *memset(void *d, int c, size_t n)
{
    for (size_t i=0; i<n; i++) ((u8 *)d)[i]=c;
    return d;
}
