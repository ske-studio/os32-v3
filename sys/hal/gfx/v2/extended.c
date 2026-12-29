#include "gfx2_sw.h"
#include "extended.h"
#include "os32_gfx2_ext2d.h"
#include "video.h"
#include "overlay.h"
#include "os32_gfx2_mpeg.h"
#include "os32_gfx2_3d.h"
#include "exec_caller_contract.h"
#include "arch_cpu.h"
#include "display_provider.h"

int gfx2_ext_video_decode(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *);

static int adapter_status(const struct gfx2_adapter *adapter, u32 gen)
{
    if (!adapter) return OS32_ERR_INVAL;
    if (adapter->gen != gen) return OS32_ERR_STALE;
    if (adapter->state != GFX2_AD_OK) return OS32_ERR_IO;
    return (adapter->flags & GFX2_AF_ACTIVE) ? 0 : OS32_ERR_NOSYS;
}

static u32 command_bytes(u32 code)
{
    if (code == GFX2_EXT_PAL_BLIT) return sizeof(GFX2_PalBlit);
    if (code == GFX2_EXT_MASKED_ROP) return sizeof(GFX2_MaskedRop);
    if (code == GFX2_EXT_COMPOSITE) return sizeof(GFX2_Composite);
    if (code == GFX2_EXT_VIDEO_UPLOAD) return sizeof(GFX2_VideoUpload);
    if (code == GFX2_EXT_OVERLAY_SET) return sizeof(GFX2_VideoOverlaySet);
    if (code == GFX2_EXT_OVERLAY_OFF) return sizeof(GFX2_VideoOverlayOff);
    if (code == GFX2_EXT_VIDEO_BLIT) return sizeof(GFX2_VideoBlit);
    if (code == GFX2_EXT_VIDEO_DECODE) return sizeof(GFX2_VideoDecode);
    return sizeof(GFX2_ExtHeader);
}

int gfx2_extended_for(const struct gfx2_ext_caller *caller, u32 a, u32 gen,
                      const GFX2_ExtHeader *cmd)
{
    GFX2_ExtHeader header;
    struct gfx2_adapter *adapter = gfx2_adapter_get(a);
    int rc = adapter_status(adapter, gen);
    if (rc) return rc;
    if (!copy_caller_bytes(&caller->access, cmd, &header, sizeof(header)))
        return OS32_ERR_INVAL;
    if (header.code == GFX2_EXT_LIST) return gfx2_ext_list(caller, adapter, cmd);
    if (header.code == GFX2_EXT_PROP) return gfx2_ext_prop(caller, adapter, cmd);
    if (header.code == GFX2_EXT_MPEG_BLOCK) return OS32_ERR_INVAL;
    if (header.code == GFX2_EXT_VIDEO_DECODE && header.bytes == command_bytes(header.code))
        return gfx2_ext_video_decode(caller, adapter, cmd);
    if (header.code == GFX2_EXT_PAL_BLIT && header.bytes == command_bytes(header.code))
        return gfx2_ext_2d(caller, adapter, cmd);
    if (header.code < GFX2_EXT_MASKED_ROP || header.code > GFX2_EXT_VIDEO_BLIT ||
        header.bytes != command_bytes(header.code))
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

static bool picture_supported(struct gfx2_adapter *a, struct gfx2_surf *y, struct gfx2_surf *uv)
{
    struct gfx2_surf ry, rc, map;
    gfx2_probe_surf(a, GFX2_FMT_RGB565, 64, 64, &ry);
    gfx2_probe_surf(a, GFX2_FMT_ARGB8888, 32, 32, &rc);
    gfx2_probe_surf(a, GFX2_FMT_ARGB8888, 4, 64, &map);
    struct gfx2_ext_ref refs[] = {
        {.s=y, .access=GFX2_CPU_W}, {.s=uv, .access=GFX2_CPU_W},
        {.s=&ry, .access=GFX2_CPU_R}, {.s=&rc, .access=GFX2_CPU_R}, {.s=&map, .access=GFX2_CPU_R}
    };
    struct {
        GFX2_ExtList list;
        GFX2_MpegPicture pic;
    } probe = {
        .list.h = {GFX2_EXT_LIST, sizeof(probe)},
        .pic = {.h={GFX2_EXT_MPEG_PICTURE, sizeof(probe.pic)},
                .dst={.fmt=GFX2_VIDEO_FMT_NV12, .w=64, .h=64, .p={{1,0},{2,0}}},
                .res_y={3,0}, .res_c={4,0}, .map={5,0}}
    };
    struct gfx2_ext x = {&probe.list.h, sizeof(probe), refs, 5};
    struct gfx2_exec ex = {.ext = &x};
    return !a->be->check(a->ctx, &ex);
}

static void gfx2_mpeg_caps(struct gfx2_adapter *a, GFX2_ExtCaps *caps)
{
    caps->now_sw = caps->exact = 1;
    if (!arch_cpu_3d_ok() || !a->caps.tier3d_now) return;
    struct gfx2_surf y, uv;
    gfx2_probe_surf(a, GFX2_FMT_INDEX8, 64, 64, &y);
    gfx2_probe_surf(a, GFX2_FMT_RGB565, 32, 32, &uv);
    struct gfx2_ext_ref refs[] = {{.s=&y, .access=GFX2_CPU_W}, {.s=&uv, .access=GFX2_CPU_W}};
    struct {
        GFX2_ExtList list;
        GFX2_MpegMacroblock mb;
    } probe = {
        .list.h = {GFX2_EXT_LIST, sizeof(probe)},
        .mb = {.h={GFX2_EXT_MPEG_BLOCK, sizeof(probe.mb)},
               .dst={.fmt=GFX2_VIDEO_FMT_NV12, .w=64, .h=64, .p={{1,0},{2,0}}},
               .stage=GFX2_MPEG_STAGE_DEQUANT, .cbp=63}
    };
    for (int i = 0; i < 6; ++i) probe.mb.coeff[i][0] = 1;
    struct gfx2_ext x = {&probe.list.h, sizeof(probe), refs, 2};
    struct gfx2_exec ex = {.ext = &x};
    caps->hw = caps->now_hw = !a->be->check(a->ctx, &ex) || picture_supported(a, &y, &uv);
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
    } else if (code == GFX2_EXT_MASKED_ROP || code == GFX2_EXT_COMPOSITE) {
        if (code == GFX2_EXT_COMPOSITE) {
            struct gfx2_surf dst, src;
            gfx2_probe_surf(adapter, GFX2_FMT_XRGB8888, 64, 64, &dst);
            gfx2_probe_surf(adapter, GFX2_FMT_XRGB8888, 64, 64, &src);
            struct gfx2_ext_ref ref[] = {{.s = &dst, .access = GFX2_CPU_W},
                                        {.s = &src, .access = GFX2_CPU_R}};
            GFX2_Composite c = {.h = {code, sizeof(c)}, .dst = 1, .src = 2,
                .rule = GFX2_RULE_OVER, .w = 64, .hgt = 64};
            u32 how;
            if (!gfx2_ext_single(adapter, &c.h, ref, 2, NULL, 1, &how) && how == GFX2_HOW_HW)
                caps.hw = caps.now_hw = 1;
        } else if (adapter->provider) {
            caps.hw = (adapter->provider->ext2d_hw >> code) & 1u;
            caps.now_hw = (adapter->provider->ext2d_now >> code) & 1u;
        }
        caps.now_sw = caps.exact = 1;
    } else if (code == GFX2_EXT_PAL_BLIT) {
        static const GFX2_PalBlit p = {.h = {GFX2_EXT_PAL_BLIT, sizeof(p)},
            .op = {.op = GFX2_OP_STRETCH, .rop = GFX2_ROP_SRCCOPY, .dst = 1, .src = 2,
                   .dw = 64, .dh = 64, .sw = 64, .sh = 64}};
        struct gfx2_surf dst, src;
        gfx2_probe_surf(adapter, GFX2_FMT_INDEX8, 64, 64, &src);
        struct gfx2_ext_ref ref[] = {{.s = &dst, .access = GFX2_CPU_W},
                                    {.s = &src, .access = GFX2_CPU_R}};
        int supported = 1;
        for (int i = 0; i < 2; ++i) {
            u32 how;
            gfx2_probe_surf(adapter, i ? GFX2_FMT_XRGB8888 : GFX2_FMT_RGB565, 64, 64, &dst);
            if (gfx2_ext_single(adapter, &p.h, ref, 2, NULL, 1, &how) || how != GFX2_HOW_HW)
                supported = 0;
        }
        caps.hw = caps.now_hw = caps.exact = supported;
    } else if (code == GFX2_EXT_LIST || (code >= 0x20000 && code < 0x30000)) {
        int supported = 1;
        if (code != GFX2_EXT_LIST) {
            u32 usage = (code >> 8) & 255, fmt = code & 255;
            if (!usage || usage > 0x3f || !fmt || (fmt > 10 && fmt < GFX2_FMT_Z16) ||
                fmt > GFX2_FMT_GR16) return OS32_ERR_INVAL;
            struct gfx2_surf s = {.pool = GFX2_POOL_VRAM, .shape = GFX2_SHAPE_2D,
                .w = 64, .h = 64, .d = 1, .levels = 1, .samples = 1, .usage = usage, .fmt = fmt,
                .adapter = adapter->index};
            struct gfx2_surf_layout layout;
            supported = !gfx2_surf_layout(adapter, &s, &layout);
        }
        if (supported) {
            int cpu = arch_cpu_3d_ok();
            caps.hw = adapter->caps.tier3d_hw != 0;
            caps.now_hw = cpu && adapter->caps.tier3d_now;
            caps.now_sw = cpu && code == GFX2_EXT_LIST;
        }
    } else if (code == GFX2_EXT_MPEG_BLOCK) {
        gfx2_mpeg_caps(adapter, &caps);
    } else return OS32_ERR_INVAL;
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
    struct gfx2_exec hw;
    if (!rc && ex.how == GFX2_HOW_SW && !gfx2_dkey_check(adapter, &ex, &hw))
        *how = GFX2_HOW_HW;
    return rc;
}

void gfx2_probe_surf(const struct gfx2_adapter *a, u32 fmt, u32 w, u32 h, struct gfx2_surf *out)
{
    u32 pitch = (w * gfx2_fmt_bytes(fmt) + 63) & ~63u;
    *out = (struct gfx2_surf){.adapter = a->index, .pool = GFX2_POOL_VRAM,
        .state = GFX2_ST_IDLE, .shape = GFX2_SHAPE_2D, .d = 1, .levels = 1, .samples = 1,
        .fmt = fmt, .w = w, .h = h, .pitch = pitch, .bytes = pitch * h};
}

int gfx2_ext_single(struct gfx2_adapter *a, const GFX2_ExtHeader *rec,
                    const struct gfx2_ext_ref *ref, u32 nref,
                    const struct gfx2_rect *clip, int check, u32 *how)
{
    struct gfx2_ext x = {rec, rec->bytes, ref, nref};
    struct gfx2_exec ex = {.ext = &x};
    if (clip) ex.clip = *clip;
    int rc = a->state == GFX2_AD_OK ? a->be->check(a->ctx, &ex) : OS32_ERR_NOSYS;
    if (rc == OS32_ERR_NOSYS) {
        *how = GFX2_HOW_NOSUPPORT;
        return check ? 0 : rc;
    }
    if (rc) return rc;
    *how = GFX2_HOW_HW;
    if (check) return 0;

    u32 f = gfx2_fence_reserve(a);
    if (!f) return OS32_ERR_STALE;
    rc = a->be->emit(a->ctx, &ex, f);
    if (rc) {
        gfx2_fence_commit_fail_refs(a, f, ref, nref, rc);
        return OS32_ERR_IO;
    }
    if (gfx2_fence_commit_refs(a, f, ref, nref)) return OS32_ERR_IO;
    rc = a->be->kick(a->ctx);
    if (rc) {
        gfx2_fence_commit_fail(a, f, NULL, NULL, rc);
        return OS32_ERR_IO;
    }
    return 0;
}

int gfx2_ext_prop(const struct gfx2_ext_caller *caller, struct gfx2_adapter *a,
                  const GFX2_ExtHeader *cmd)
{
    const struct caller_access *access = &caller->access;
    GFX2_Prop p;
    if (!copy_caller_bytes(access, cmd, &p, sizeof(p)) ||
        p.h.code != GFX2_EXT_PROP || p.h.bytes != sizeof(p) ||
        p.item < 1 || p.item > 8 || p.set > 1) return OS32_ERR_INVAL;
    u32 head = p.head;
    if ((p.item == 6 || p.item == 7) ? head >= a->heads : head != 0)
        return OS32_ERR_INVAL;
    void *out = (void *)p.out;
    if (p.set) {
        if (out || p.item == 1) return OS32_ERR_INVAL;
        if (access->app_id != gfx_screen_owner() ||
            (a->prop_owner && a->prop_owner != access->owner)) return OS32_ERR_BUSY;
    } else if (p.value || !check_caller_write_range(access, out, 4)) return OS32_ERR_INVAL;

    p.out = 0;
    struct gfx2_prop_record prop = {.p = p, .saved = a->prop_saved[head],
                                    .dirty = a->prop_dirty[head]};
    struct gfx2_ext x = {&prop.p.h, sizeof(p), NULL, 0};
    struct gfx2_exec ex = {.ext = &x};
    int rc = a->be->check(a->ctx, &ex);
    if (rc) return rc;
    i32 v[2];
    if (!p.set) {
        rc = a->be->readback(a->ctx, &ex, (u8 *)v);
        if (rc) return rc;
        return copy_to_caller(access, out, v, sizeof(v[0])) ? 0 : OS32_ERR_INVAL;
    }

    /* Publish the restore values only after all reads for this write succeed. */
    GFX2_Prop read = {.h = p.h, .head = head};
    x.rec = &read.h;
    u32 first = p.item == 8 ? 2 : p.item, last = p.item == 8 ? 5 : p.item;
    u32 dirty = 0;
    i32 saved[9];
    for (u32 item = first; item <= last; item++) {
        if (a->prop_dirty[head] & (1u << item)) continue;
        read.item = item;
        rc = a->be->readback(a->ctx, &ex, (u8 *)v);
        if (rc == OS32_ERR_NOSYS) continue;
        if (rc) return rc;
        saved[item] = v[1];
        dirty |= 1u << item;
    }
    for (u32 item = first; item <= last; item++)
        if (dirty & (1u << item)) a->prop_saved[head][item] = saved[item];
    a->prop_dirty[head] |= dirty;
    if (dirty) a->prop_owner = access->owner;
    prop.dirty = a->prop_dirty[head];
    x.rec = &prop.p.h;
    return a->be->emit(a->ctx, &ex, 0);
}
