#define GFX2_PIXEL_POOL_FIXTURE
#include "pixel_surface.h"

#ifdef __PPC__
int display_provider_present_ok(void) { return 1; }
void *memcpy(void *, const void *, u32) __attribute__((alias("kmemcpy")));
void *memset(void *, int, u32) __attribute__((alias("kmemset")));
#endif
void gfxsync_profile(const GfxSyncCtx *ctx, char out[16]) { __builtin_trap(); }
#include "extended.h"
#include "os32_gfx2_ext2d.h"

static const void *input;
static u32 input_bytes;
int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{
    __builtin_trap();
}

int copy_caller_bytes(const struct caller_access *c, const void *p, void *dst, u32 len)
{
    if (c->owner != app.owner || p != input || len > input_bytes) return 0;
    kmemcpy(dst, p, len);
    return 1;
}
int copy_to_caller(const struct caller_access *c, void *p, const void *src, u32 len)
{
    if (c->owner != app.owner || len != sizeof(GFX2_ExtCaps)) return 0;
    kmemcpy(p, src, len);
    return 1;
}
static int execute(const GFX2_ExtHeader *cmd)
{
    input = cmd;
    input_bytes = cmd->bytes;
    return gfx2_extended(device->index, device->gen, cmd);
}
