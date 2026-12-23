#include "gx_internal.h"
#include <stdlib.h>

#include <string.h>

extern KernelAPI *kapi;

#ifdef GX_SHLIB
void *gx_alloc_zero(u32 bytes)
{
    void *ptr = kapi->mem_alloc(bytes);
    if (ptr) memset(ptr, 0, bytes);
    return ptr;
}

void gx_release(void *ptr)
{
    if (ptr) kapi->mem_free(ptr);
}
#else
void *gx_alloc_zero(u32 bytes)
{
    return calloc(1, bytes);
}

void gx_release(void *ptr)
{
    free(ptr);
}
#endif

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

static int read_head(GX *g, GFX2_HeadInfo *out)
{
    GFX2_Caps caps;
    int rc = GX_CALL(g, caps, g->a, &caps, sizeof(caps));
    if (rc) return rc;
    for (u32 i = 0; i < caps.heads; i++) {
        rc = GX_CALL(g, head_info, g->a, i, out);
        if (rc || out->attached) return rc;
        if (g->wm) break;
    }
    return OS32_ERR_INVAL;
}

int gx_head_now(GX *g, GFX2_HeadInfo *out)
{
    if (!out) return OS32_ERR_INVAL;
    int rc = gx_live(g);
    return rc ? rc : read_head(g, out);
}

/* After mode_set the head has already been read to retire scan candidates. */
static int refresh_draw(GX *g, GFX2_HeadInfo *head)
{
    GFX2_SessionInfo session;
    GFX2_SurfaceDesc desc;
    u32 sid;
    int rc = GX_CALL(g, session_info, g->a, &session);
    if (rc) return rc;
    if (session.adapter_gen != g->ag) return OS32_ERR_STALE;
    GFX2_HeadInfo current;
    if (!head) {
        rc = read_head(g, &current);
        if (rc) return rc;
        head = &current;
    }
    if (!head->attached) return OS32_ERR_INVAL;
    rc = GX_CALL(g, screen_surface, g->a, head->head, GFX2_ROLE_DRAW, &sid);
    if (!rc) rc = GX_CALL(g, surface_desc, sid, &desc);
    if (rc) return rc;
    if (!g->screen || g->screen->desc.sid != sid || g->screen->desc.gen != desc.gen) {
        GXSurface *screen = gx_alloc_zero(sizeof(*screen));
        if (!screen) return OS32_ERR_NOSPC;
        *screen = (GXSurface){.gx=g, .screen=1, .desc=desc, .next=g->surfaces};
        if (g->screen) invalidate_borrowers(g);
        g->surfaces = g->screen = screen;
    }
    g->head = *head;
    if (session.transfer_fmt == GFX2_FMT_INDEX8 && g->index_rgb) {
        gx_release(g->index_rgb);
        g->index_rgb = NULL;
    }
    g->session = session;
    return 0;
}

int gx_screen_refresh(GX *g)
{
    return refresh_draw(g, NULL);
}

static int open_gx(const WmGfx *wm, enum gx_kind kind, u32 id, GX **out)
{
    if (!out) return OS32_ERR_INVAL;
    GX *g = gx_alloc_zero(sizeof(*g));
    if (!g) return OS32_ERR_NOSPC;
    g->queue = gx_alloc_zero(sizeof(*g->queue));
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
    if (rc) { gx_release(g->queue); gx_release(g); }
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
    GX *b = gx_alloc_zero(sizeof(*b));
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

int gfx2_draw_screen_info(GX *g, int *w, int *h, unsigned long *colors)
{
    GXSurface *screen;
    int rc = gfx2_draw_screen(g, &screen);
    if (rc) return rc;
    if (!w || !h || !colors) return OS32_ERR_INVAL;
    *w = screen->desc.w;
    *h = screen->desc.h;
    *colors = g->owner->session.colors;
    return 0;
}

static int find_mode(GX *g, const GFX2_HeadInfo *head, u32 id, GFX2_ModeInfo *mode)
{
    for (u32 fmt = 0; fmt < 32; fmt++) {
        if (!(head->fmt_scanout & (1ul << fmt))) continue;
        int n = GX_CALL(g, mode_count, g->a, head->head, fmt);
        if (n < 0) return n;
        for (int i = 0; i < n; i++) {
            int rc = GX_CALL(g, mode_get, g->a, head->head, fmt, i, mode);
            if (rc) return rc;
            if (mode->id == id) return 0;
        }
    }
    return OS32_ERR_INVAL;
}

/* Keep both ownership records until the active scan is known or detached. */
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

int gx_quiesce(GX *g)
{
    if (!g || g->kind != GX_OWNER) return OS32_ERR_INVAL;
    int rc = gx_sync(g);
    if (!rc) rc = close_locked_bands(g);
    for (GX *b = g->borrowers; !rc && b; b = b->next)
        rc = close_locked_bands(b);
    return rc;
}

static int close_only(GX *g, int rc)
{
    invalidate_borrowers(g);
    g->screen = NULL;
    g->owner = NULL;
    return rc;
}

int gfx2_draw_mode(GX *g, u32 id)
{
    if (gx_exclusive(g)) return OS32_ERR_BUSY;
    int rc = gx_live(g);
    if (rc) return rc;
    if (g->kind != GX_OWNER) return OS32_ERR_BUSY;
    /* An empty queue does not check the adapter generation. */
    u32 ag;
    rc = GX_CALL(g, adapter_gen, g->a, &ag);
    if (rc) return rc;
    if (ag != g->ag) return close_only(g, OS32_ERR_STALE);
    GFX2_ModeInfo mode;
    GFX2_HeadInfo head;
    rc = read_head(g, &head);
    if (rc) return rc;
    rc = find_mode(g, &head, id, &mode);
    if (!rc) rc = gx_quiesce(g);
    if (rc) return rc;
    u32 candidate = head.scanout_sid;
    u32 scan_pool = mode.reserved;
    if (scan_pool) {
        rc = GX_CALL(g, surface_create, g->a, mode.w, mode.h, mode.fmt, scan_pool,
                     GFX2_USE_SCANOUT, &candidate);
        if (rc) return rc;
        g->pending_candidate = candidate;
    }
    rc = GX_CALL(g, mode_set, g->a, head.head, head.connector_mask, id, candidate);
    int refresh = GX_CALL(g, adapter_gen, g->a, &ag);
    if (!refresh && ag != g->ag) refresh = OS32_ERR_STALE;
    if (refresh) return close_only(g, rc ? rc : refresh);
    refresh = GX_CALL(g, head_info, g->a, head.head, &head);
    if (!refresh) refresh = retire_candidates(g, head.scanout_sid);
    if (!refresh && !rc) refresh = refresh_draw(g, &head);
    if (refresh) return close_only(g, rc ? rc : refresh);
    return rc;
}

/* Keep the screen records for STALE checks until close. */
static int release_surfaces(GX *g, int discard)
{
    int first = 0;
    GXSurface **p = &g->surfaces;
    while (*p) {
        GXSurface *s = *p;
        if (s->screen) { p = &s->next; continue; }
        if (s->locked) {
            int rc = GX_CALL(g, unlock, s->desc.sid);
            if (rc && !discard) return rc;
            s->locked = 0;
            if (!first) first = rc;
        }
        int rc = GX_CALL(g, surface_free, s->desc.sid);
        if (rc && !discard) return rc;
        if (!first) first = rc;
        *p = s->next;
        gx_release(s);
    }
    return first;
}

int gx_screen_rebind(GX *g)
{
    if (!g || g->kind != GX_OWNER) return OS32_ERR_INVAL;
    int rc = gx_live(g);
    if (rc) return rc;
    u32 ag;
    rc = GX_CALL(g, adapter_gen, g->a, &ag);
    if (rc) return close_only(g, rc);
    if (ag != g->ag) {
        invalidate_borrowers(g);
        g->screen = NULL;
        release_surfaces(g, 1);
        g->queue->count = g->queue->bytes = g->queue->fence = 0;
        g->queue->completed = 0;
        g->candidate = g->pending_candidate = 0;
        g->ag = ag;
    }
    rc = gx_screen_refresh(g);
    return rc ? close_only(g, rc) : 0;
}

int gfx2_draw_close(GX *g)
{
    return gx_close(&g);
}

/* Errors can also be reported after release. Keep the handle only for retry. */
int gx_close(GX **handle)
{
    GX *g = *handle;
    if (!g) return OS32_ERR_INVAL;
    int first = 0;
    if (g->owner && !g->closed) {
        first = gx_sync(g);
        if (first && first != OS32_ERR_STALE && first != OS32_ERR_IO) return first;
        if (first) g->owner->queue->count = g->owner->queue->bytes = 0;
    }
    int discard = first != 0 || !g->owner;
    int rc = release_surfaces(g, discard);
    if (rc && !discard) return rc;
    if (!first) first = rc;
    if (g->kind == GX_OWNER && !g->closed) {
        rc = GX_CALL(g, display_leave, g->a);
        if (rc && rc != OS32_ERR_IO) return first ? first : rc;
        invalidate_borrowers(g);
        g->closed = 1;
        gx_release(g->pc98);
        g->pc98 = NULL;
        if (!first) first = rc;
    }
    if (first) {
        /* A scan reference defers backing release in the HAL. */
        if (g->candidate) GX_CALL(g, surface_free, g->candidate);
        if (g->pending_candidate) GX_CALL(g, surface_free, g->pending_candidate);
    } else {
        rc = retire_candidates(g, 0);
        if (rc) return rc;
    }
    if (g->kind == GX_BORROW && g->owner) {
        GX **b = &g->owner->borrowers;
        while (*b != g) b = &(*b)->next;
        *b = g->next;
    }
    while (g->surfaces) {
        GXSurface *s = g->surfaces;
        g->surfaces = s->next;
        gx_release(s);
    }
    gx_release(g->index_rgb);
    gx_release(g->queue);
    gx_release(g);
    *handle = NULL;
    return first;
}
