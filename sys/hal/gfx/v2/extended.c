#include "gfx2_sw.h"
#include "extended.h"
#include "reserved_caps.h"

static int adapter_status(const struct gfx2_adapter *adapter, u32 gen)
{
    if (!adapter) return OS32_ERR_INVAL;
    if (adapter->gen != gen) return OS32_ERR_STALE;
    if (adapter->state != GFX2_AD_OK) return OS32_ERR_IO;
    return (adapter->flags & GFX2_AF_ACTIVE) ? 0 : OS32_ERR_NOSYS;
}

static int reserved_command(u32 code)
{
    return (code >= GFX2_EXT_MASKED_ROP && code <= GFX2_EXT_VIDEO_BLIT) ||
           (code >= GFX2_EXT_3D_DRAW && code <= GFX2_EXT_3D_QUERY);
}

int gfx2_ext_copy(const struct gfx2_ext_caller *caller, const void *original,
                  u32 offset, void *dst, u32 len)
{
    u32 base = (u32)original;
    return offset <= U32_MAX - base &&
           copy_caller_bytes(&caller->access, (const void *)(base + offset), dst, len);
}

int gfx2_extended_for(const struct gfx2_ext_caller *caller, u32 a, u32 gen,
                      const GFX2_ExtHeader *cmd)
{
    GFX2_ExtHeader header;
    int rc = adapter_status(gfx2_adapter_get(a), gen);
    if (rc) return rc;
    if (!gfx2_ext_copy(caller, cmd, 0, &header, sizeof(header)) ||
        header.bytes != sizeof(header) || !reserved_command(header.code))
        return OS32_ERR_INVAL;
    return OS32_ERR_NOSYS;
}

int gfx2_ext_caps_for(const struct gfx2_ext_caller *caller, u32 a, u32 gen,
                      u32 code, GFX2_ExtCaps *out)
{
    GFX2_ExtCaps caps = {0};
    struct gfx2_adapter *adapter = gfx2_adapter_get(a);
    int rc = adapter_status(adapter, gen);
    if (rc) return rc;
    if (code != GFX2_EXT_TILED_SURFACE && !reserved_command(code)) return OS32_ERR_INVAL;
    if (code == GFX2_EXT_TILED_SURFACE || code >= GFX2_EXT_3D_DRAW)
        gfx2_reserved_caps(adapter->provider, code, &caps);
    return copy_to_caller(&caller->access, out, &caps, sizeof(caps)) ? 0 : OS32_ERR_INVAL;
}

int gfx2_extended(u32 a, u32 gen, const GFX2_ExtHeader *cmd)
{
    struct gfx2_ext_caller caller;
    if (!caller_access_get_user(&caller.access)) return OS32_ERR_INVAL;
    return gfx2_extended_for(&caller, a, gen, cmd);
}

int gfx2_ext_caps(u32 a, u32 gen, u32 code, GFX2_ExtCaps *out)
{
    struct gfx2_ext_caller caller;
    if (!caller_access_get_user(&caller.access)) return OS32_ERR_INVAL;
    return gfx2_ext_caps_for(&caller, a, gen, code, out);
}
/* Reserved until the owning gfx-lib2 stage. */
int gfx2_display_enter(u32 mode, u32 *adapter, u32 *gen)
{
    (void)mode;
    (void)adapter;
    (void)gen;
    return OS32_ERR_NOSYS;
}

int gfx2_display_leave(u32 adapter)
{
    (void)adapter;
    return OS32_ERR_NOSYS;
}

int gfx2_palette_get(u32 a, u32 first, u32 count, u32 *rgb)
{
    (void)a;
    (void)first;
    (void)count;
    (void)rgb;
    return OS32_ERR_NOSYS;
}

int gfx2_session_info(u32 a, GFX2_SessionInfo *out)
{
    (void)a;
    (void)out;
    return OS32_ERR_NOSYS;
}

int gfx2_check_actual(u32 a, u32 gen, const GFX2_Op *op, u32 *how)
{
    (void)a;
    (void)gen;
    (void)op;
    (void)how;
    return OS32_ERR_NOSYS;
}

int gfx2_present_draw(u32 a, u32 head, i16 x, i16 y, u16 w, u16 h)
{
    (void)a;
    (void)head;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    return OS32_ERR_NOSYS;
}

int gfx2_surface_free_ref(u32 a, u32 alloc_ag, u32 sid, u32 sg, u32 *gone)
{
    (void)a;
    (void)alloc_ag;
    (void)sid;
    (void)sg;
    (void)gone;
    return OS32_ERR_NOSYS;
}
