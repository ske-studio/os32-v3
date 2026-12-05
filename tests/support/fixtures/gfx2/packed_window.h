#include "sys/hal/gfx/sync/sync_int.h"
#include "os32_gfx2.h"

/* The endpoint supplies a byte-addressable aperture to the product rows API. */
static int window_read(void *base, u32 offset, u32 *value)
{
    const u8 *p = (const u8 *)base + offset;
    *value = p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
    return 0;
}

static GfxSyncCtx window(u8 *base, u32 bytes, u32 pitch)
{
    return (GfxSyncCtx){
        .t = {.va = base, .opaque = base, .bytes = bytes, .pitch = pitch,
              .fmt = GFX2_FMT_INDEX8, .read32 = window_read},
        .cfg = {.unit = 1, .read = GFXSYNC_R_DIRECT}
    };
}
