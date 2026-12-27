/* HAL v2 GeForce display enumeration. */
#include "gf_v2.h"
#include "sys/dev/video/geforce/display/api.h"

u32 gf_v2_route_index(const struct gf4_ctx *c, const struct gf4_route *r)
{
    u32 i;
    for (i = 0; i < c->nroutes; i++)
        if (c->routes[i].connector == r->connector && c->routes[i].type == r->type &&
            c->routes[i].or_mask == r->or_mask) return i;
    return c->nroutes;
}

static const struct gf4_test_ops *display(void)
{
    const struct gf4_test_ops *ops = gf_v2_disp();
    return ops && ops->ctx && ops->ctx->state ? ops : 0;
}

int gf_v2_enum_head(void *ctx, u32 head, GFX2_HeadInfo *out)
{
    const struct gf4_test_ops *ops = display();
    GFX2_HeadInfo v = {0};
    (void)ctx;
    if (head >= GF4_HEADS || !out) return OS32_ERR_INVAL;
    if (!ops) return OS32_ERR_IO;
    const struct gf4_head_image *h = &ops->ctx->state->head[head];
    v.head = head;
    v.fmt_scanout = (1u << GFX2_FMT_INDEX8) | (1u << GFX2_FMT_RGB565) | (1u << GFX2_FMT_XRGB8888);
    v.max_w = v.max_h = 4096;
    if (h->enabled) {
        u32 route = gf_v2_route_index(ops->ctx, &h->route);
        v.attached = 1;
        if (route < 32) v.connector_mask = h->route.clone_mask ? h->route.clone_mask : 1u << route;
        v.w = h->mode.t.hd; v.h = h->mode.t.vd; v.mode_id = h->mode.id;
    }
    *out = v;
    return 0;
}

static int paired(const struct gf4_ctx *c, const struct gf4_route *r)
{
    u32 i;
    if (r->type != GF4_ANALOG && r->type != GF4_TMDS) return 0;
    for (i = 0; i < c->nroutes; i++)
        if (c->routes[i].connector == r->connector &&
            ((r->type == GF4_ANALOG && c->routes[i].type == GF4_TMDS) ||
             (r->type == GF4_TMDS && c->routes[i].type == GF4_ANALOG))) return 1;
    return 0;
}

/* One module instance serves one adapter. A reloaded module starts empty. */
enum { ROUTE_COUNT = sizeof(((struct gf4_dcb_values *)0)->routes) / sizeof(struct gf4_route) };
static struct edid_range {
    u8 connector, i2c, type, head_mask;
    u16 blocks;
} detected[ROUTE_COUNT];
static struct gfx_monitor_range ranges[ROUTE_COUNT];

int gf_v2_enum_conn(void *ctx, u32 conn, GFX2_ConnectorInfo *out)
{
    const struct gf4_test_ops *ops = display();
    u8 b[128]; u32 dl = 0, i; int rc, pair;
    (void)ctx;
    if (!out) return OS32_ERR_INVAL;
    if (!ops) return OS32_ERR_IO;
    struct gf4_ctx *c = ops->ctx;
    if (conn >= c->nroutes || conn >= ROUTE_COUNT) return OS32_ERR_INVAL;
    const struct gf4_route *r = &c->routes[conn];
    const struct gfx_monitor_range *range = &ranges[conn];
    struct edid_range *known = &detected[conn];
    if (known->connector != r->connector || known->i2c != r->i2c_index ||
        known->type != r->type || known->head_mask != r->head_mask)
        *known = (struct edid_range){r->connector,r->i2c_index,r->type,r->head_mask,0};
    *out = (GFX2_ConnectorInfo){0};
    for (i = 0; i < c->nroutes; i++)
        if (gf4_clone_pair(r, &c->routes[i])) out->clone_mask |= 1u << i;
    pair = paired(c, r);
    out->id = conn; out->possible_heads = r->head_mask & 3;
    if (r->type == GF4_TV) {
        out->type = c->tv_subconnector == 2 ? GFX2_CONN_TV_SVIDEO : GFX2_CONN_TV_COMPOSITE;
        out->status = !c->tv_sense_valid ? GFX2_CONN_UNKNOWN : c->tv_pin_mask ? GFX2_CONN_ON : GFX2_CONN_OFF;
    } else {
        out->type = pair ? GFX2_CONN_DVI_I : r->type == GF4_ANALOG ? GFX2_CONN_VGA : GFX2_CONN_DVI_D;
        out->status = GFX2_CONN_UNKNOWN;
        rc = gf_v2_deadline(c->ch, GF3_TIMEOUT_US, &dl);
        if (!rc) rc = gf4_ddc_probe(c, r->i2c_index, dl);
        if (!rc) rc = ops->ddc_read(c, r->i2c_index, 0, b, dl);
        u8 checksum = 0;
        if (!rc) for (i = 0; i < sizeof(b); ++i) checksum += b[i];
        if (!rc && !checksum && b[0] == 0 && b[1] == 255 && b[2] == 255 && b[3] == 255 &&
            b[4] == 255 && b[5] == 255 && b[6] == 255 && b[7] == 0) {
            out->status = !pair || (!!(b[20] & 128) == (r->type == GF4_TMDS)) ? GFX2_CONN_ON : GFX2_CONN_OFF;
            known->blocks = out->status == GFX2_CONN_ON ? 1u + b[126] : 0;
            /* EDID base block, display product name descriptor (0xfc). */
            for (u32 pos = 54; known->blocks && pos < 126; pos += 18) {
                const u8 *d = b + pos;
                if (d[0] || d[1] || d[2] || d[3] != 0xfc) continue;
                u32 n = 0;
                while (n < 13 && d[5+n] >= ' ' && d[5+n] <= '~') {
                    out->monitor_name[n] = d[5+n];
                    n++;
                }
                while (n && out->monitor_name[n-1] == ' ') n--;
                out->monitor_name[n] = 0;
                break;
            }
            if (known->blocks && c->data && c->data->edid_range)
                c->data->edid_range(b, &ranges[conn]);
        }
    }
    out->edid_blocks = known->blocks;
    if (known->blocks) out->range_src = GFX2_RANGE_EDID;
    else if (c->declared_routes & (1u << conn)) {
        out->range_src = GFX2_RANGE_DECLARED;
        range = c->declared;
    }
    if (out->range_src) {
        out->h_min_khz = range->h_min_khz;
        out->h_max_khz = range->h_max_khz;
        out->v_min_hz = range->v_min_hz;
        out->v_max_hz = range->v_max_hz;
        out->pixclk_max_khz = range->pixclk_max_khz;
    }
    for (i = 0; i < c->state->nmodes; i++)
        if (gf4_mode_on_route(c,i,r)) { out->preferred_mode_id = c->state->modes[i].id; break; }
    return 0;
}

int gf_v2_enum_mode(void *ctx, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    const struct gf4_test_ops *ops = display(); u32 i, j;
    (void)ctx;
    if (!out || head >= GF4_HEADS || fmt < 1 || fmt > 10) return OS32_ERR_INVAL;
    if (!ops) return OS32_ERR_IO;
    struct gf4_ctx *c = ops->ctx;
    if (fmt > 3) return OS32_ERR_INVAL;
    for (i = 0; i < c->state->nmodes; i++) {
        const struct gf4_mode *m = &c->state->modes[i];
        if ((u32)m->fmt + 1 != fmt) continue;
        u16 mask = 0;
        for (j = 0; j < c->nroutes && j < GF_V2_CONN_BITS; j++)
            if (gf4_mode_on_route(c,i,&c->routes[j]) && (c->routes[j].head_mask & (1u << head)))
                mask |= 1u << j;
        if (!mask || index--) continue;
        if (!m->t.ht || !m->t.vt) return OS32_ERR_INVAL;
        *out = (GFX2_ModeInfo){.conn_mask=mask};
        out->id = m->id; out->w = m->t.hd; out->h = m->t.vd; out->fmt = fmt;
        out->pixclk_khz = m->t.khz; out->htotal = m->t.ht; out->vtotal = m->t.vt;
        gfx2_mode_fill_timing(out);
        out->flags = m->t.flags & 15;
        return 0;
    }
    return OS32_ERR_INVAL;
}

int gf_v2_edid(void *ctx, u32 conn, u32 block, u8 *out)
{
    const struct gf4_test_ops *ops = display(); u8 b[128]; u32 dl = 0; int rc; u32 i;
    (void)ctx;
    if (!out || block > 255) return OS32_ERR_INVAL;
    if (!ops) return OS32_ERR_IO;
    struct gf4_ctx *c = ops->ctx;
    if (conn >= c->nroutes || conn >= ROUTE_COUNT) return OS32_ERR_INVAL;
    if (c->routes[conn].type == GF4_TV) return OS32_ERR_NOSYS;
    rc = gf_v2_deadline(c->ch, GF3_TIMEOUT_US, &dl);
    if (!rc) rc = ops->ddc_read(c, c->routes[conn].i2c_index, block, b, dl);
    if (rc) return OS32_ERR_IO;
    for (i = 0; i < 128; i++) out[i] = b[i];
    return 0;
}
