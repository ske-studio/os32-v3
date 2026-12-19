#include "session.h"
#include "gfx2_int.h"
#include "../gfx.h"
#include "os32_kapi_shared.h"

/* Only the foreground shell may lend its display to a full-screen child. */
static struct {
    const struct gfx2_session_ops *ops;
    void *image;
    int parent, child;
    u32 generation;
    int stopped, restored;
} suspended;

int gfx2_session_start(const struct gfx2_session_ops *ops, int parent, int child,
                       u32 generation, u32 mode)
{
    void *image = 0;
    if (suspended.ops) return OS32_ERR_BUSY;
    int rc = ops->capture(&image);
    if (rc) return rc;
    rc = ops->rebind(mode);
    if (rc && ops->stop()) {
        ops->console();
        ops->drop(image);
        return OS32_ERR_IO;
    }
    if (rc == 1) rc = ops->start(mode);
    if (rc) {
        if (ops->restore(image)) {
            ops->console();
            ops->drop(image);
            return OS32_ERR_IO;
        }
        /* Keep only the restore notification until this child's owner exit. */
        ops->drop(image);
        image = 0;
    }
    suspended.ops = ops;
    suspended.image = image;
    suspended.parent = parent;
    suspended.child = child;
    suspended.generation = generation;
    suspended.restored = rc != 0;
    suspended.stopped = suspended.restored;
    return rc;
}

static int session_matches(int child, u32 generation)
{
    return suspended.ops && suspended.child == child &&
           suspended.generation == generation;
}

int gfx2_session_child(int child, u32 generation)
{
    return session_matches(child, generation) && !suspended.stopped;
}

static __attribute__((noinline)) int stop_child(void)
{
    if (!suspended.stopped)
        suspended.stopped = suspended.ops->stop() ? OS32_ERR_IO : 1;
    return suspended.stopped < 0 ? OS32_ERR_IO : 0;
}

int gfx2_session_stop(int child, u32 generation)
{
    return session_matches(child, generation) ? stop_child() : 0;
}

int gfx_resume_parent(int parent, int child, u32 generation)
{
    const struct gfx2_session_ops *ops = suspended.ops;
    if (suspended.parent != parent || !session_matches(child, generation)) return 0;
    if (suspended.restored) {
        suspended.ops = 0;
        return 1;
    }
    int rc = stop_child();
    if (!rc) rc = ops->restore(suspended.image);
    if (rc) ops->console();
    /* The snapshot is CPU-only. Any unconfirmed device references remain
     * with the adapter and the exiting address space. */
    ops->drop(suspended.image);
    suspended.ops = 0;
    return rc ? OS32_ERR_IO : 1;
}

int gfx2_session_info(u32 index, GFX2_SessionInfo *out)
{
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    if (!a || !out) return OS32_ERR_INVAL;
    GFX2_SessionInfo info = { .owner_app = gfx_screen_owner(), .adapter_gen = a->gen };
    if (a->state == GFX2_AD_OK) {
        GFX2_ModeInfo mode;
        u32 id = a->head[0].mode_id;
        const GfxMode *current = id ? NULL : gfx_backend_mode(a->v1);
        if (current || (id && !gfx2_mode_find(a, 0, id, &mode))) {
            info.display_fmt = current ? current->format : mode.fmt;
            info.transfer_fmt = info.display_fmt ? info.display_fmt : GFX2_FMT_INDEX8;
            if (info.display_fmt == GFX2_FMT_PLANAR4) {
                info.colors = 16;
                info.lease_mask = 0xff7e;
            }
        }
        for (u32 h = 0; !info.colors && h < a->heads; h++) {
            GFX2_HeadInfo hi;
            if (a->be->enum_head(a->ctx, h, &hi) || !hi.attached) continue;
            u32 fmt;
            if (!h && current) fmt = current->format;
            else if (gfx2_mode_find(a, h, a->head[h].mode_id, &mode)) continue;
            else fmt = mode.fmt;
            if (fmt == GFX2_FMT_INDEX8) {
                info.colors = 256;
                info.lease_first = 16;
                info.lease_count = 240;
            }
        }
    }
    *out = info;
    return 0;
}
