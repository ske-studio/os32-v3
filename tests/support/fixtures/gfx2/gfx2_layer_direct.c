#include "../fail.h"
#include "gfx2_sync_lock.c"
#include "gfx2_sw.h"
#include "layer_private.h"

struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];
static struct layer_head head;
struct gfx2_surf *gfx2_find_alias(u32 a, u32 h, u32 role) { return &surf; }

static int check(void)
{
    void *va;
    u32 pitch;
    reset();
    direct();
    adapter.heads = 1;
    surf.role = GFX2_ROLE_DISPLAY;
    if (gfx2_lock(1, 0, &va, &pitch) || !reads || gfx2_unlock(1) || allocated)
        FAIL("unbound staging");
    reset();
    direct();
    surf.role = GFX2_ROLE_DISPLAY;
    head.bind = &adapter.head[0].binding;
    head.bind->layers = &head;
    struct gfx2_surf draw = surf;
    u8 pixel = 37;
    draw.kva = &pixel;
    head.bind->alias = &draw;
    head.current[0].visible = 1;
    display[0] = 41;
    gfx2_surfs[2] = surf;
    gfx2_surfs[2].sid = 2;
    gfx2_surfs[2].flags = gfx2_surfs[2].role = 0;
    u32 flags[] = {0, GFX2_LOCK_READONLY, GFX2_LOCK_DISCARD};
    for (u32 sid = 1; sid <= 2; ++sid)
        for (int i = 0; i < 3; ++i)
            if (gfx2_lock(sid, flags[i], &va, &pitch) != OS32_ERR_BUSY || allocated ||
                begin_calls || reads || writes || map_calls || display[0] != 41 ||
                pixel != 37 || !head.current[0].visible) FAIL("bound lock");
    sync_mode = GFXSYNC_SHADOW;
    if (layer_raw_busy(&adapter, &surf)) FAIL("shadow alias");
    if (gfx2_lock(2, 0, &va, &pitch) != OS32_ERR_BUSY) FAIL("shadow scan");
    return 0;
}

void direct_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(check()));
    __builtin_unreachable();
}
