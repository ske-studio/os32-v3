#include "media_int.h"
#include "../../../sys/include/endian_be.h"
#include "os32_gfx2_3d.h"

static int decode(MVout *v, u32 action, u32 arg)
{
    GFX2_VideoDecode cmd = {
        .h = {GFX2_EXT_VIDEO_DECODE, sizeof(cmd)}, .action = action
    };
    if (action == GFX2_VIDEO_START) cmd.codec = v->mpv.codec;
    if (action == GFX2_VIDEO_INPUT) {
        cmd.packet = v->mpv.packet;
        cmd.length = arg;
    }
    if (action == GFX2_VIDEO_OUTPUT) cmd.dst = v->fa[arg].frame;
    return kapi->gfx2_extended(v->a, v->ag, &cmd.h);
}

static void release(MVout *v)
{
    GFX2_VideoRef p = v->mpv.packet;
    if (!p.sid) return;
    u32 gone;
    kapi->gfx2_surface_free_ref(v->a, v->ag, p.sid, p.gen, &gone);
    v->mpv.packet = (GFX2_VideoRef){0};
    v->mpv.cap = 0;
}

static int reserve(MVout *v, u32 n)
{
    if (n <= v->mpv.cap) return 0;
    release(v);
    GFX2_SurfaceSpec spec = {
        .shape = GFX2_SHAPE_BUFFER, .pool = GFX2_POOL_SYSMEM,
        .bytes = n,
        .usage = GFX2_USE_BUFFER, .levels = 1, .samples = 1
    };
    GFX2_SurfaceLayout layout;
    GFX2_SurfaceDesc desc;
    u32 sid;
    int rc = kapi->gfx2_surface_create_ex(v->a, &spec, &sid, &layout);
    if (rc < 0) return rc;
    rc = kapi->gfx2_surface_desc(sid, &desc);
    if (rc < 0) {
        kapi->gfx2_surface_free(sid);
        return rc;
    }
    v->mpv.packet = (GFX2_VideoRef){sid, desc.gen};
    v->mpv.cap = spec.bytes;
    return 0;
}

int whole_start(MVout *v)
{
    v->mpv.first = 1;
    int rc = decode(v, GFX2_VIDEO_START, 0);
    if (rc) return rc;
    rc = reserve(v, 1u << 20);
    if (rc < 0) whole_close(v);
    return rc;
}

void whole_close(MVout *v)
{
    decode(v, GFX2_VIDEO_RESET, 0);
    release(v);
}

void whole_flush(MVout *v)
{
    v->mpv.count = v->mpv.ref = 0;
    v->mpv.error = decode(v, GFX2_VIDEO_RESET, 0);
    if (!v->mpv.error) v->mpv.error = whole_start(v);
}

int whole_put(MVout *v, const MStream *s, const MUnit *u)
{
    if (v->mpv.error) return v->mpv.error;
    /* ref is one-based, zero means the reference has already been shown. */
    u32 ref = v->mpv.ref;
    if (!u) {
        if (ref) v->mpv.pts[ref-1] = s->hold_pts != MP_NOPTS ? s->hold_pts : s->disp;
        return decode(v, GFX2_VIDEO_DRAIN, 0);
    }
    if (v->mpv.count == 16) return MPV_DROP;
    u32 prefix = v->mpv.first && be32(u->p) != 0x1b3 ? s->seq_len : 0;
    if (u->n + prefix > (4u << 20)) return OS32_ERR_NOSPC;
    int rc = reserve(v, u->n + prefix);
    if (rc < 0) return rc;
    void *dst;
    u32 pitch;
    rc = kapi->gfx2_lock(v->mpv.packet.sid, GFX2_LOCK_DISCARD, &dst, &pitch);
    if (rc < 0) return rc;
    if (prefix) memcpy(dst, s->seq, prefix);
    memcpy((u8 *)dst + prefix, u->p, u->n);
    rc = kapi->gfx2_unlock(v->mpv.packet.sid);
    if (rc < 0) return rc;
    rc = decode(v, GFX2_VIDEO_INPUT, u->n + prefix);
    if (rc == OS32_ERR_INVAL) return MPV_DROP;
    if (rc) return rc;
    v->mpv.first = 0;
    if (ref && u->prev != MP_NOPTS) v->mpv.pts[ref-1] = u->prev;
    v->mpv.pts[v->mpv.count++] = u->pts;
    if (u->ref) v->mpv.ref = v->mpv.count;
    return 0;
}

int whole_get(MVout *v, MPic *out)
{
    if (v->mpv.error) return v->mpv.error;
    int slot = vout_take(v, -1, -1);
    if (slot < 0) return OS32_ERR_IO;
    int rc = decode(v, GFX2_VIDEO_OUTPUT, slot);
    if (rc) return rc < 0 ? rc : 0;
    if (!v->mpv.count) return OS32_ERR_IO;
    u32 min = 0;
    for (u32 i = 1; i < v->mpv.count; i++)
        if (v->mpv.pts[i] < v->mpv.pts[min]) min = i;
    *out = (MPic){v->mpv.pts[min], slot};
    if (v->mpv.ref == min + 1) v->mpv.ref = 0;
    else if (v->mpv.ref == v->mpv.count) v->mpv.ref = min + 1;
    v->mpv.pts[min] = v->mpv.pts[--v->mpv.count];
    return 1;
}
