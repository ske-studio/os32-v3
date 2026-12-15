#include "gfx2_sw.h"
#include "extended.h"
#include "os32_gfx2_ext2d.h"
#include "video.h"
#include "overlay.h"
#include "os32_gfx2_mpeg.h"
#include "exec_caller_contract.h"
#include "reserved_caps.h"
#include "display_provider.h"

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

static u32 command_bytes(u32 code)
{
    if (code == GFX2_EXT_MASKED_ROP) return sizeof(GFX2_MaskedRop);
    if (code == GFX2_EXT_COMPOSITE) return sizeof(GFX2_Composite);
    if (code == GFX2_EXT_VIDEO_UPLOAD) return sizeof(GFX2_VideoUpload);
    if (code == GFX2_EXT_OVERLAY_SET) return sizeof(GFX2_VideoOverlaySet);
    if (code == GFX2_EXT_OVERLAY_OFF) return sizeof(GFX2_VideoOverlayOff);
    if (code == GFX2_EXT_MPEG_BLOCK) return sizeof(GFX2_MpegBlock);
    if (code == GFX2_EXT_VIDEO_BLIT) return sizeof(GFX2_VideoBlit);
    return sizeof(GFX2_ExtHeader);
}

int gfx2_extended_for(const struct gfx2_ext_caller *caller, u32 a, u32 gen,
                      const GFX2_ExtHeader *cmd)
{
    GFX2_ExtHeader header;
    struct gfx2_adapter *adapter = gfx2_adapter_get(a);
    int rc = adapter_status(adapter, gen);
    if (rc) return rc;
    if (!copy_caller_bytes(&caller->access, cmd, &header, sizeof(header)) ||
        header.bytes != command_bytes(header.code) || !reserved_command(header.code))
        return OS32_ERR_INVAL;
    if (header.code == GFX2_EXT_MASKED_ROP || header.code == GFX2_EXT_COMPOSITE)
        return gfx2_ext_2d(caller, adapter, cmd);
    if (header.code == GFX2_EXT_OVERLAY_SET || header.code == GFX2_EXT_OVERLAY_OFF)
        return gfx2_overlay_command(caller, adapter, cmd);
    if (header.code == GFX2_EXT_VIDEO_UPLOAD)
        return gfx2_ext_video_upload(caller, adapter, cmd);
    if (header.code == GFX2_EXT_VIDEO_BLIT)
        return gfx2_ext_video_blit(caller, adapter, cmd);
    return OS32_ERR_NOSYS;
}

int gfx2_ext_caps_for(const struct gfx2_ext_caller *caller, u32 a, u32 gen,
                      u32 code, GFX2_ExtCaps *out)
{
    GFX2_ExtCaps caps = {0};
    struct gfx2_adapter *adapter = gfx2_adapter_get(a);
    int rc = adapter_status(adapter, gen);
    if (rc) return rc;
    if (code == GFX2_EXT_OVERLAY_SET || code == GFX2_EXT_OVERLAY_OFF ||
        (code >= 0x10400u && code < 0x10500u)) {
        rc = gfx2_overlay_caps(caller, adapter, code, &caps);
        if (rc) return rc;
    } else if (code == GFX2_EXT_VIDEO_UPLOAD || code == GFX2_EXT_VIDEO_BLIT ||
        (code >= 0x10000u && code < 0x12000u)) {
        rc = gfx2_video_caps(caller, adapter, code, &caps);
        if (rc) return rc;
    } else if (code != GFX2_EXT_TILED_SURFACE && !reserved_command(code)) return OS32_ERR_INVAL;
    else if (code == GFX2_EXT_MASKED_ROP || code == GFX2_EXT_COMPOSITE) {
        if (adapter->provider) {
            caps.hw = (adapter->provider->ext2d_hw >> code) & 1u;
            caps.now_hw = (adapter->provider->ext2d_now >> code) & 1u;
        }
        caps.now_sw = caps.exact = 1;
    } else if (code == GFX2_EXT_TILED_SURFACE || code >= GFX2_EXT_3D_DRAW)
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
int gfx2_check_actual(u32 a, u32 gen, const GFX2_Op *op, u32 *how)
{
    struct gfx2_adapter *adapter = gfx2_adapter_get(a);
    struct gfx2_caller caller;
    int rc = adapter_status(adapter, gen);
    if (rc) return rc;
    rc = gfx2_caller_get(&caller);
    if (rc) return rc;
    if (!op || !how) return OS32_ERR_INVAL;
    const struct gfx2_pattern empty = {0};
    struct gfx2_exec ex;
    rc = gfx2_plan_actual(adapter, op, &caller, ring3_call_from_user(), &empty, &ex);
    if (!rc) *how = ex.how;
    return rc;
}
