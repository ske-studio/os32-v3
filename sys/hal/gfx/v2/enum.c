/* HAL v2 enumeration (HAL_V2_DESIGN §9-1). */
#include "gfx2_int.h"
#include "display_provider.h"
#include "kstring.h"

int gfx2_adapter_count(void)
{
    int n = 0;
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++)
        if (gfx2_adapter_get(i)) n++;
    return n;
}

int gfx2_adapter_info(u32 index, GFX2_AdapterInfo *out)
{
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    GFX2_AdapterInfo v = {0};
    if (!a || !out) return OS32_ERR_INVAL;
    if (a->v1->name) kstrncpy(v.name, a->v1->name, sizeof(v.name));
    if (a->provider && a->provider->driver)
        kstrncpy(v.driver, a->provider->driver, sizeof(v.driver));
    v.vram_bytes = a->caps.vram_bytes; v.gart_bytes = a->caps.gart_bytes;
    v.heads = a->heads; v.connectors = a->caps.connectors;
    v.backend_kind = a->kind; v.flags = a->flags;
    *out = v;
    return 0;
}

static int enum_mode(struct gfx2_adapter *a, u32 head, u32 fmt, u32 index,
                     GFX2_ModeInfo *out)
{
    int rc;
    if (fmt) rc = a->be->enum_mode(a->ctx, head, fmt, index, out);
    else {
        if (a->be == &gfx2_lost_be || !a->v1->native_ops) return OS32_ERR_INVAL;
        rc = a->v1->native_ops->native_mode(a->v1->native_provider, head, fmt, index, out);
    }
    if (!rc) out->reserved = a->provider ? a->provider->scan_pool : 0;
    return rc;
}

int gfx2_mode_find(struct gfx2_adapter *a, u32 head, u32 id, GFX2_ModeInfo *out)
{
    for (u32 fmt = 0; fmt <= GFX2_FMT_UYVY; fmt++)
        for (u32 i = 0; !enum_mode(a, head, fmt, i, out); i++)
            if (out->id == id) return 0;
    return OS32_ERR_INVAL;
}

void gfx2_planar_head_mode(struct gfx2_adapter *a, int started)
{
    if (!a) return;
    const GfxMode *m = gfx_backend_mode(a->v1);
    for (u32 head = 0; head < a->heads; head++) {
        struct gfx2_head *h = &a->head[head];
        h->mode_id = h->conn_mask = 0;
        if (!started) continue;
        GFX2_HeadInfo info;
        if (a->be->enum_head(a->ctx, head, &info) || !info.attached) continue;
        h->conn_mask = info.connector_mask;
        h->mode_id = info.mode_id;
        if (h->mode_id || !m) continue;
        GFX2_ModeInfo mode;
        for (u32 i = 0; !enum_mode(a, head, m->format, i, &mode); i++) {
            if (mode.w == m->width && mode.h == m->height && mode.fmt == m->format) {
                h->mode_id = mode.id;
                break;
            }
        }
    }
}

int gfx2_head_info(u32 index, u32 head, GFX2_HeadInfo *out)
{
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    GFX2_HeadInfo v;
    int rc;
    if (!a || !out || head >= a->heads) return OS32_ERR_INVAL;
    rc = a->be->enum_head(a->ctx, head, &v);
    if (rc) return rc;
    v.mode_id = a->head[head].mode_id; v.scanout_sid = a->head[head].scan_sid;
    if (!v.scanout_sid && a->provider && a->provider->fixed_scan) {
        struct gfx2_surf *display = gfx2_find_alias(index, head, GFX2_ROLE_DISPLAY);
        if (display) v.scanout_sid = display->sid;
    }
    GFX2_ModeInfo mode;
    if (!enum_mode(a, head, 0, 0, &mode)) v.fmt_scanout |= 1u;
    if (a->head[head].conn_mask) v.connector_mask = a->head[head].conn_mask;
    *out = v;
    return 0;
}

int gfx2_connector_info(u32 index, u32 conn, GFX2_ConnectorInfo *out)
{
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    GFX2_ConnectorInfo v;
    int rc;
    if (!a || !out || conn >= a->caps.connectors) return OS32_ERR_INVAL;
    rc = a->be->enum_conn(a->ctx, conn, &v);
    if (rc) return rc;
    *out = v;
    return 0;
}

int gfx2_connector_edid(u32 index, u32 conn, u32 block, u8 *out)
{
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    GFX2_ConnectorInfo info;
    u8 data[128];
    int rc;
    if (!a || !out || block > 255) return OS32_ERR_INVAL;
    rc = gfx2_connector_info(index, conn, &info);
    if (rc) return rc;
    if (block >= info.edid_blocks)
        return block || info.edid_blocks ? OS32_ERR_INVAL : OS32_ERR_NOSYS;
    rc = a->be->edid(a->ctx, conn, block, data);
    if (!rc) kmemcpy(out, data, sizeof(data));
    return rc;
}

int gfx2_mode_count(u32 index, u32 head, u32 fmt)
{
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    GFX2_ModeInfo mode;
    int rc;
    u32 n = 0;
    if (!a || head >= a->heads || fmt > GFX2_FMT_UYVY) return OS32_ERR_INVAL;
    if (!fmt && (a->be == &gfx2_lost_be || !a->v1->native_ops)) return OS32_ERR_INVAL;
    while ((rc = enum_mode(a, head, fmt, n, &mode)) == 0) n++;
    return rc == OS32_ERR_INVAL ? (int)n : rc;
}

int gfx2_mode_get(u32 index, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *out)
{
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    GFX2_ModeInfo v;
    int count, rc;
    if (!a || !out) return OS32_ERR_INVAL;
    count = gfx2_mode_count(index, head, fmt);
    if (count < 0) return count;
    if (i >= (u32)count) return OS32_ERR_INVAL;
    rc = enum_mode(a, head, fmt, i, &v);
    if (!rc) *out = v;
    return rc;
}

int gfx2_v1_enum_head(const GfxBackend *v1, u32 head, GFX2_HeadInfo *out)
{
    const GfxMode *m;
    GFX2_HeadInfo v = {0};
    if (!v1 || !out || head) return OS32_ERR_INVAL;
    m = gfx_backend_mode(v1);
    if (m) {
        v.w = m->width; v.h = m->height; v.max_w = m->width; v.max_h = m->height;
        if (m->format >= GFX2_FMT_INDEX8 && m->format <= GFX2_FMT_XRGB8888)
            v.fmt_scanout = 1UL << m->format;
    }
    for (u32 i = 0; i < v1->mode_count; i++) {
        u32 fmt = v1->modes[i].format;
        if (fmt >= GFX2_FMT_INDEX8 && fmt <= GFX2_FMT_XRGB8888)
            v.fmt_scanout |= 1UL << fmt;
    }
    v.attached = 1; v.connector_mask = 1;
    *out = v;
    return 0;
}

int gfx2_v1_enum_conn(const GfxBackend *v1, u32 conn, GFX2_ConnectorInfo *out)
{
    GFX2_ConnectorInfo v = {0};
    if (!v1 || !out || conn) return OS32_ERR_INVAL;
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++) {
        struct gfx2_adapter *a = gfx2_adapter_get(i);
        if (a && a->v1 == v1) {
            v.type = a->provider ? a->provider->connector_type : 0;
            break;
        }
    }
    v.range_src = GFX2_RANGE_DEVICE;
    v.possible_heads = v.clone_mask = 1; v.status = GFX2_CONN_ON;
    *out = v;
    return 0;
}

int gfx2_v1_enum_mode(const GfxBackend *v1, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *out)
{
    u32 n = 0;
    if (!v1 || !out || head || fmt < 1 || fmt > GFX2_FMT_UYVY) return OS32_ERR_INVAL;
    for (u32 k = 0; k < v1->mode_count; k++) {
        const GfxMode *m = &v1->modes[k];
        if (m->format != fmt) continue;
        if (n++ == i) {
            GFX2_ModeInfo v = {0};
            v.id = m->hw_mode ? m->hw_mode : k + 1;
            v.w = m->width; v.h = m->height; v.fmt = fmt;
            v.conn_mask = 1;
            v.pixclk_khz = m->pixclk_khz;
            v.htotal = m->htotal; v.vtotal = m->vtotal;
            gfx2_mode_fill_timing(&v);
            *out = v;
            return 0;
        }
    }
    return OS32_ERR_INVAL;
}
