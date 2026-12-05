#include "gx_internal.h"
#include <stdlib.h>

extern KernelAPI *kapi;

int gx_live(GX *g)
{
    if (!g) return OS32_ERR_INVAL;
    if (!g->owner || g->owner->closed) return OS32_ERR_STALE;
    if (!g->wm) {
        u32 app, ledger, generation;
        int rc = g->api->caller_identity(&app, &ledger, &generation);
        if (rc) return rc;
        if (app != g->app || ledger != g->ledger || generation != g->generation)
            return OS32_ERR_STALE;
    }
    return 0;
}

static void invalidate_borrowers(GX *g)
{
    while (g->borrowers) {
        GX *b = g->borrowers;
        g->borrowers = b->next;
        b->owner = b->next = NULL;
    }
}

int gx_screen_refresh(GX *g)
{
    GFX2_SessionInfo session;
    GFX2_Caps caps;
    GFX2_HeadInfo head;
    GFX2_SurfaceDesc desc;
    u32 sid;
    int rc = GX_CALL(g, session_info, g->a, &session);
    if (rc) return rc;
    if (session.adapter_gen != g->ag) return OS32_ERR_STALE;
    rc = GX_CALL(g, caps, g->a, &caps, sizeof(caps));
    if (rc) return rc;
    for (u32 i = 0; ; i++) {
        if (i == caps.heads) return OS32_ERR_INVAL;
        rc = GX_CALL(g, head_info, g->a, i, &head);
        if (rc) return rc;
        if (head.attached) break;
    }
    rc = GX_CALL(g, screen_surface, g->a, head.head, GFX2_ROLE_DRAW, &sid);
    if (!rc) rc = GX_CALL(g, surface_desc, sid, &desc);
    if (rc) return rc;
    if (!g->screen || g->screen->desc.sid != sid || g->screen->desc.gen != desc.gen) {
        GXSurface *screen = malloc(sizeof(*screen));
        if (!screen) return OS32_ERR_NOSPC;
        *screen = (GXSurface){.gx=g, .screen=1, .desc=desc, .next=g->surfaces};
        invalidate_borrowers(g);
        g->surfaces = g->screen = screen;
    }
    g->head = head;
    g->session = session;
    return 0;
}

static int open_gx(const WmGfx *wm, enum gx_kind kind, u32 id, GX **out)
{
    if (!out) return OS32_ERR_INVAL;
    GX *g = calloc(1, sizeof(*g));
    if (!g) return OS32_ERR_NOSPC;
    g->queue = calloc(1, sizeof(*g->queue));
    int rc = g->queue ? 0 : OS32_ERR_NOSPC;
    g->wm = wm;
    g->api = wm ? NULL : kapi;
    g->owner = g;
    g->kind = kind;
    if (!rc && !wm) rc = g->api->caller_identity(&g->app, &g->ledger, &g->generation);
    if (!rc && kind == GX_ATTACH) {
        g->a = id;
        rc = GX_CALL(g, adapter_gen, id, &g->ag);
    } else if (!rc) {
        rc = GX_CALL(g, display_enter, id, &g->a, &g->ag);
        if (!rc) {
            rc = gx_screen_refresh(g);
            if (rc) GX_CALL(g, display_leave, g->a);
        }
    }
    if (rc) { free(g->queue); free(g); }
    else *out = g;
    return rc;
}

int gx_enter_wm(const WmGfx *wm, u32 mode, GX **out)
{
    if (!wm || wm->version != 1 || wm->size < 144) return OS32_ERR_VERSION;
    return open_gx(wm, GX_OWNER, mode, out);
}

int gfx2_draw_enter(u32 mode, GX **out) { return open_gx(NULL, GX_OWNER, mode, out); }
int gfx2_draw_attach(u32 a, GX **out) { return open_gx(NULL, GX_ATTACH, a, out); }

int gfx2_draw_borrow_display(GX *g, GX **out)
{
    int rc = gx_live(g);
    if (rc) return rc;
    if (!out || g->kind != GX_OWNER || !g->screen) return OS32_ERR_INVAL;
    GX *b = calloc(1, sizeof(*b));
    if (!b) return OS32_ERR_NOSPC;
    *b = (GX){.kind=GX_BORROW,.wm=g->wm,.api=g->api,.owner=g,.app=g->app,
              .ledger=g->ledger,.generation=g->generation,.a=g->a,.ag=g->ag,.next=g->borrowers};
    g->borrowers = b;
    *out = b;
    return 0;
}

int gfx2_draw_screen(GX *g, GXSurface **out)
{
    int rc = gx_live(g);
    if (rc) return rc;
    if (!out || !g->owner->screen) return OS32_ERR_INVAL;
    *out = g->owner->screen;
    return 0;
}

static int find_mode(GX *g, u32 id, GFX2_ModeInfo *mode)
{
    for (u32 fmt = 0; fmt < 32; fmt++) {
        if (!(g->head.fmt_scanout & (1ul << fmt))) continue;
        int n = GX_CALL(g, mode_count, g->a, g->head.head, fmt);
        if (n < 0) return n;
        for (int i = 0; i < n; i++) {
            int rc = GX_CALL(g, mode_get, g->a, g->head.head, fmt, i, mode);
            if (rc) return rc;
            if (mode->id == id) return 0;
        }
    }
    return OS32_ERR_INVAL;
}

/* A failed refresh leaves both ownership records intact until the head is known. */
static int retire_candidates(GX *g, u32 active)
{
    if (g->candidate && g->candidate != active) {
        int rc = GX_CALL(g, surface_free, g->candidate);
        if (rc) return rc;
        g->candidate = 0;
    }
    if (g->pending_candidate) {
        if (g->pending_candidate == active) {
            g->candidate = active;
        } else {
            int rc = GX_CALL(g, surface_free, g->pending_candidate);
            if (rc) return rc;
        }
        g->pending_candidate = 0;
    }
    return 0;
}

static int close_locked_bands(GX *g)
{
    for (GXSurface *s = g->surfaces, *next; s; s = next) {
        next = s->next;
        if (!s->locked) continue;
        int rc = gx_row_close(s);
        if (rc) return rc;
    }
    return 0;
}

int gfx2_draw_mode(GX *g, u32 id)
{
    int rc = gx_live(g);
    if (rc) return rc;
    if (g->kind != GX_OWNER) return OS32_ERR_BUSY;
    GFX2_ModeInfo mode;
    rc = gx_screen_refresh(g);
    if (!rc) rc = retire_candidates(g, g->head.scanout_sid);
    if (!rc) rc = find_mode(g, id, &mode);
    if (!rc) rc = gx_sync(g);
    if (rc) return rc;
    rc = close_locked_bands(g);
    for (GX *b = g->borrowers; !rc && b; b = b->next)
        rc = close_locked_bands(b);
    if (rc) return rc;
    u32 candidate = g->head.scanout_sid;
    u32 scan_pool = mode.reserved;
    if (scan_pool) {
        rc = GX_CALL(g, surface_create, g->a, mode.w, mode.h, mode.fmt, scan_pool,
                     GFX2_USE_SCANOUT, &candidate);
        if (rc) return rc;
        g->pending_candidate = candidate;
    }
    rc = GX_CALL(g, mode_set, g->a, g->head.head, g->head.connector_mask, id, candidate);
    int refresh = gx_screen_refresh(g);
    if (refresh) {
        invalidate_borrowers(g);
        g->screen = NULL;
        return rc ? rc : refresh;
    }
    int retire = retire_candidates(g, g->head.scanout_sid);
    return rc ? rc : retire;
}

int gfx2_draw_close(GX *g)
{
    if (!g) return OS32_ERR_INVAL;
    if (g->owner && !g->closed) {
        int rc = gx_sync(g);
        if (rc) return rc;
    }
    GXSurface **p = &g->surfaces;
    while (*p) {
        GXSurface *s = *p;
        if (s->screen) { p = &s->next; continue; }
        if (s->locked) {
            int rc = GX_CALL(g, unlock, s->desc.sid);
            if (rc) return rc;
            s->locked = 0;
        }
        int rc = GX_CALL(g, surface_free, s->desc.sid);
        if (rc) return rc;
        *p = s->next;
        free(s);
    }
    if (g->kind == GX_OWNER && !g->closed) {
        int rc = GX_CALL(g, display_leave, g->a);
        if (rc && rc != OS32_ERR_IO) return rc;
        invalidate_borrowers(g);
        g->closed = 1;
        if (rc) {
            /* A failed stop leaves any unconfirmed scan backing with the HAL. */
            if (g->candidate) GX_CALL(g, surface_free, g->candidate);
            if (g->pending_candidate) GX_CALL(g, surface_free, g->pending_candidate);
            g->candidate = g->pending_candidate = 0;
            return rc;
        }
    }
    int retire = retire_candidates(g, 0);
    if (retire) return retire;
    if (g->kind == GX_BORROW && g->owner) {
        GX **b = &g->owner->borrowers;
        while (*b != g) b = &(*b)->next;
        *b = g->next;
    }
    while (g->surfaces) {
        GXSurface *s = g->surfaces;
        g->surfaces = s->next;
        free(s);
    }
    free(g->queue);
    free(g);
    return 0;
}
