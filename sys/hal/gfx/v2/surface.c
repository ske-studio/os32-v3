/* HAL v2 surface table and lifetime (HAL_V2_DESIGN §§7, 11-2, 12-1). */
#include "gfx2_int.h"
#include "kstring.h"
#include "sys/hal/gfx/v2/gfx2_exec.h"
#include "pgalloc.h"
#include "paging.h"

#define SURF_SLOT_BITS 10
#define SURF_GEN_MASK ((1UL << (32 - SURF_SLOT_BITS)) - 1)
#define SURF_USAGE (GFX2_USE_RENDER2D | GFX2_USE_SCANOUT | GFX2_USE_CURSOR | \
                    GFX2_USE_STAGING | GFX2_USE_TEXTURE)

struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];

static void surf_generation(struct gfx2_surf *s, u32 gen)
{
    s->gen = gen & SURF_GEN_MASK;
    /* Zero is the absent source/head sentinel, never a live sid. */
    if (!s->gen) s->gen = 1;
    s->sid = (s->gen << SURF_SLOT_BITS) | (u32)(s - gfx2_surfs);
}

static struct gfx2_surf *surf_slot(void)
{
    for (u32 i = 0; i < GFX2_MAX_SURFACES; i++)
        if (gfx2_surfs[i].state == GFX2_ST_FREE) return &gfx2_surfs[i];
    return NULL;
}

static void surf_clear(struct gfx2_surf *s)
{
    u32 gen = s->gen + 1;
    kmemset(s, 0, sizeof(*s));
    surf_generation(s, gen);
}

static int surf_done(struct gfx2_surf *s)
{
    struct gfx2_adapter *a = gfx2_adapter_get(s->adapter);
    return a && gfx2_fence_done(a, s->last_write) && gfx2_fence_done(a, s->last_read);
}

struct gfx2_surf *gfx2_surf_get(u32 sid, u32 owner, int *rc)
{
    struct gfx2_surf *s = &gfx2_surfs[sid & (GFX2_MAX_SURFACES - 1)];
    struct gfx2_caller c;
    *rc = OS32_ERR_STALE;
    if (!sid || s->state == GFX2_ST_FREE || s->sid != sid) return NULL;
    if ((s->flags & GFX2_SF_ALIAS) && !s->role) return NULL;
    *rc = OS32_ERR_INVAL;
    if (s->owner == GFX2_OWNER_SCREEN) {
        if (gfx2_caller_get(&c) || c.owner != owner || c.app_id != gfx_screen_owner()) return NULL;
    } else if (s->owner != owner) return NULL;
    *rc = 0;
    return s;
}

static int surf_backing_free(struct gfx2_adapter *a, struct gfx2_surf *s)
{
    if (s->pool == GFX2_POOL_VRAM) return gfx2_heap_free(&a->heap, s->heap_off);
    if (s->pool == GFX2_POOL_GART) return gfx2_gart_free(a, s);
    return gfx2_sysmem_free(s);
}

int gfx2_surf_new(struct gfx2_adapter *a, u16 w, u16 h, u8 fmt, u8 pool,
                  u8 usage, u32 owner, struct gfx2_surf **out)
{
    GFX2_SurfaceSpec spec = {.w = w, .h = h, .d = 1, .fmt = fmt, .pool = pool,
                             .usage = usage, .levels = 1, .samples = 1};
    struct gfx2_surf_layout layout;
    return gfx2_surf_new_ex(a, &spec, owner, out, &layout);
}

static int surf_spec_valid(const GFX2_SurfaceSpec *p)
{
    if (p->shape > GFX2_SHAPE_BUFFER || p->pool < GFX2_POOL_VRAM || p->pool > GFX2_POOL_SYSMEM ||
        (p->usage & ~(SURF_USAGE | GFX2_USE_TARGET | GFX2_USE_BUFFER)) ||
        ((p->usage & GFX2_USE_TARGET) && p->pool != GFX2_POOL_VRAM) ||
        p->zero[0] || p->zero[1] || p->zero[2]) return 0;
    if (p->shape == GFX2_SHAPE_BUFFER || (p->usage & GFX2_USE_BUFFER))
        return p->shape == GFX2_SHAPE_BUFFER && p->usage == GFX2_USE_BUFFER &&
               !p->w && !p->h && !p->d && !p->fmt && p->bytes &&
               p->levels == 1 && p->samples == 1 && !p->tiling;
    u32 size = p->w > p->h ? p->w : p->h;
    if (p->d > size) size = p->d;
    return p->w && p->h && p->d && (p->shape == GFX2_SHAPE_VOLUME || p->d == 1) &&
           (p->shape != GFX2_SHAPE_CUBE || p->w == p->h) &&
           ((p->fmt >= GFX2_FMT_INDEX8 && p->fmt <= GFX2_FMT_UYVY) ||
            (p->fmt >= GFX2_FMT_Z16 && p->fmt <= GFX2_FMT_GR16)) &&
           (p->samples == 1 || p->samples == 2 || p->samples == 4) && p->tiling <= 1 &&
           p->levels && p->levels <= 13 && (size >> (p->levels - 1));
}

static u32 level_size(u32 n, u32 i)
{
    return (n >> i) ? n >> i : 1;
}

u32 gfx2_fmt_bytes(u32 fmt)
{
    static const u8 block_bytes[] = {2, 4, 2, 2, 8, 16, 16, 8, 16, 4, 4};
    if (!fmt || (fmt > GFX2_FMT_UYVY && fmt < GFX2_FMT_Z16) || fmt > GFX2_FMT_GR16) return 0;
    return fmt >= GFX2_FMT_Z16 ? block_bytes[fmt - GFX2_FMT_Z16] :
              (fmt == GFX2_FMT_XRGB8888 || fmt == GFX2_FMT_ARGB8888) ? 4 :
              (fmt == GFX2_FMT_INDEX8 || fmt == GFX2_FMT_A8 || fmt == GFX2_FMT_L8) ? 1 : 2;
}

static int linear_layout(const struct gfx2_surf *s, u32 align, struct gfx2_surf_layout *l)
{
    u32 fmt = s->fmt, cpp = gfx2_fmt_bytes(fmt);
    u32 block = fmt >= GFX2_FMT_DXT1 && fmt <= GFX2_FMT_DXT5 ? 4 : 1;
    unsigned long long total = 0;
    if (!align || (align & (align - 1))) return OS32_ERR_INVAL;
    for (u32 i = 0; i < s->levels; i++) {
        u32 row = (level_size(s->w, i) + block - 1) / block * cpp;
        u32 pitch = (row + align - 1) & ~(align - 1);
        u32 rows = (level_size(s->h, i) + block - 1) / block;
        unsigned long long slice = (unsigned long long)pitch * rows;
        if (slice > ~0u) return OS32_ERR_INVAL;
        l->level[i] = (GFX2_SurfaceLevel){total, pitch, slice};
        total += slice * level_size(s->d, i);
        if (total > ~0u) return OS32_ERR_INVAL;
    }
    if (s->shape == GFX2_SHAPE_CUBE) {
        l->face_bytes = total;
        total *= 6;
        if (total > ~0u) return OS32_ERR_INVAL;
    }
    l->bytes = total;
    return 0;
}

int gfx2_surf_layout(struct gfx2_adapter *a, const struct gfx2_surf *s,
                     struct gfx2_surf_layout *l)
{
    int sys = s->pool == GFX2_POOL_SYSMEM;
    int simple = s->shape == GFX2_SHAPE_2D && s->levels == 1 && s->samples == 1 &&
                 !s->tiling && s->fmt < GFX2_FMT_Z16 && !(s->usage & GFX2_USE_TARGET);
    kmemset(l, 0, sizeof(*l));
    l->levels = s->levels;
    l->align = (s->usage & GFX2_USE_SCANOUT) ? a->caps.scanout_align : a->caps.offset_align;
    if ((s->flags & GFX2_SF_ALIAS) || (simple && s->pitch)) {
        l->levels = 1;
        l->bytes = s->bytes;
        l->level[0] = (GFX2_SurfaceLevel){0, s->pitch, s->pitch * s->h - s->lead};
        return 0;
    }
    if (sys && (s->samples != 1 || s->tiling || s->fmt == GFX2_FMT_YUY2 ||
                s->fmt == GFX2_FMT_UYVY)) return OS32_ERR_NOSYS;
    if (s->shape == GFX2_SHAPE_BUFFER) {
        l->bytes = s->bytes;
        if (!sys && a->be->layout) {
            int rc = a->be->layout(a->ctx, s, l);
            if (rc) return rc;
            if (l->bytes < s->bytes) return OS32_ERR_INVAL;
            *l = (struct gfx2_surf_layout){.bytes = l->bytes, .align = l->align, .levels = 1};
        }
        l->level[0] = (GFX2_SurfaceLevel){0, l->bytes, l->bytes};
        return 0;
    }
    int texture = (s->usage & GFX2_USE_TEXTURE) && !(s->usage & GFX2_USE_SCANOUT);
    if (!sys && (!simple || (texture && a->be->layout))) {
        if (!a->be->layout) return OS32_ERR_NOSYS;
        int rc = a->be->layout(a->ctx, s, l);
        if (simple && rc == OS32_ERR_NOSYS) {
            *l = (struct gfx2_surf_layout){.levels = 1, .align = a->caps.offset_align};
            goto linear;
        }
        if (rc) return rc;
        int cube = s->shape == GFX2_SHAPE_CUBE;
        if (l->levels != s->levels || (cube && 6ULL * l->face_bytes > l->bytes))
            return OS32_ERR_INVAL;
        for (u32 i = 0; i < s->levels; i++) {
            GFX2_SurfaceLevel *v = &l->level[i];
            if (v->off + (unsigned long long)v->slice_bytes * level_size(s->d, i) >
                (cube ? l->face_bytes : l->bytes)) return OS32_ERR_INVAL;
        }
        return 0;
    }
linear:
    if (!sys && (s->w > a->caps.max_w || s->h > a->caps.max_h)) return OS32_ERR_INVAL;
    if (!sys && !(a->caps.fmt_surface & (1UL << s->fmt))) return OS32_ERR_NOSYS;
    int rc = linear_layout(s, a->caps.pitch_align, l);
    if (!sys && l->level[0].pitch > a->caps.max_pitch) return OS32_ERR_INVAL;
    return rc;
}

int gfx2_surf_new_ex(struct gfx2_adapter *a, const GFX2_SurfaceSpec *p, u32 owner,
                     struct gfx2_surf **out, struct gfx2_surf_layout *layout)
{
    struct gfx2_caller c;
    if (!surf_spec_valid(p)) return OS32_ERR_INVAL;
    u8 pool = p->pool;
    struct gfx2_surf tmp = {.adapter = a->index, .alloc_ag = a->gen, .owner = owner,
        .w = p->w, .h = p->h, .d = p->d, .fmt = p->fmt, .pool = pool, .usage = p->usage,
        .shape = p->shape, .levels = p->levels, .samples = p->samples, .tiling = p->tiling,
        .bytes = p->shape == GFX2_SHAPE_BUFFER ? p->bytes : 0};
    int rc = gfx2_surf_layout(a, &tmp, layout);
    if (rc) return rc;
    if (pool == GFX2_POOL_GART && (gfx2_caller_get(&c) || c.owner != owner || !c.as))
        return OS32_ERR_INVAL;
    struct gfx2_surf *s = surf_slot();
    if (!s) {
        u32 completed, failed;
        rc = gfx2_fence_query(a->index, &completed, &failed);
        if (rc) return rc;
        s = surf_slot();
        if (!s) return OS32_ERR_NOSPC;
    }
    struct gfx2_surf prior = *s;
    *s = tmp;
    s->gen = prior.gen;
    s->pitch = layout->level[0].pitch;
    if (pool == GFX2_POOL_GART && s->shape == GFX2_SHAPE_2D && s->levels == 1) {
        s->lead = layout->level[0].off;
        layout->level[0].off = 0;
    }
    s->bytes = layout->bytes;
    s->raw = !!(layout->flags & GFX2_LAYOUT_RAW);
    if (pool == GFX2_POOL_VRAM) {
        u32 offset_align = layout->align;
        if (offset_align < PAGE_SIZE) offset_align = PAGE_SIZE;
        rc = gfx2_heap_alloc(&a->heap, s->bytes, offset_align, &s->heap_off);
        if (rc == OS32_ERR_NOSPC) {
            u32 completed, failed;
            rc = gfx2_fence_query(a->index, &completed, &failed);
            if (!rc) rc = gfx2_heap_alloc(&a->heap, s->bytes, offset_align, &s->heap_off);
        }
        s->gpu_off = s->heap_off;
    } else if (pool == GFX2_POOL_GART) rc = gfx2_gart_alloc(a, s, owner);
    else rc = gfx2_sysmem_alloc(s, owner);
    if (rc) goto empty;
    if (pool != GFX2_POOL_SYSMEM) {
        rc = a->be->alloc(a->ctx, s);
        if (rc) goto backing;
    }
    if (pool == GFX2_POOL_VRAM) {
        rc = a->be->kva(a->ctx, s, &s->kva);
        if (rc == OS32_ERR_NOSYS) s->kva = NULL;
        else if (rc) goto release;
    }
    if (pool == GFX2_POOL_GART) {
        u32 va;
        rc = gfx2_map(s, c.as, &va);
        if (rc) goto release;
    }
    surf_generation(s, s->gen ? s->gen : 1);
    s->state = GFX2_ST_IDLE;
    *out = s;
    return 0;
release:
    if (pool != GFX2_POOL_SYSMEM && a->be->release(a->ctx, s)) goto keep;
backing:
    if (surf_backing_free(a, s)) goto keep; /* creation rollback */
empty:
    *s = prior;
    return rc;
keep:
    /* Failed cleanup follows the same KEEP/owner-release path as destroy. */
    surf_generation(s, s->gen ? s->gen : 1);
    s->state = GFX2_ST_IDLE;
    s->flags |= GFX2_SF_KEEP;
    return rc;
}

static void surf_alias_shape(struct gfx2_surf *s, const struct gfx2_alias_desc *d)
{
    s->w = d ? d->w : 0; s->h = d ? d->h : 0;
    s->pitch = d ? d->pitch : 0; s->bytes = d ? d->bytes : 0;
    s->gpu_off = d ? d->gpu_off : 0; s->kva = d ? d->kva : NULL;
    s->role = d ? d->role : 0;
    if (d) {
        s->adapter = d->adapter; s->fmt = d->fmt; s->pool = d->pool;
        s->head = d->head;
    }
    s->last_read = s->last_write = 0;
    s->dirty = (struct gfx2_rect){0};
}

void gfx2_draw_publish(struct gfx2_surf *s, const struct gfx2_alias_desc *desc)
{
    surf_alias_shape(s, desc);
}

int gfx2_surf_alias(struct gfx2_adapter *a, const struct gfx2_alias_desc *d,
                    struct gfx2_surf **out)
{
    struct gfx2_surf *s;
    if (!d || d->adapter != a->index || d->head >= a->heads ||
        (d->role != GFX2_ROLE_DISPLAY && d->role != GFX2_ROLE_CLIENT && d->role != GFX2_ROLE_DRAW) ||
        (d->pool != GFX2_POOL_VRAM && d->pool != GFX2_POOL_SYSMEM)) return OS32_ERR_INVAL;
    s = surf_slot();
    if (!s) return OS32_ERR_FULL;
    s->owner = GFX2_OWNER_SCREEN;
    s->usage = GFX2_USE_SCANOUT | GFX2_USE_V1;
    s->flags = GFX2_SF_ALIAS;
    s->d = s->levels = s->samples = 1;
    surf_alias_shape(s, d);
    surf_generation(s, s->gen ? s->gen : 1);
    s->state = GFX2_ST_IDLE;
    *out = s;
    return 0;
}

/* A newly allocated alias has no mapping or scanout reference to release. */
void gfx2_surf_alias_discard(struct gfx2_surf *s)
{
    surf_clear(s);
}

int gfx2_surf_alias_update(struct gfx2_surf *s, const struct gfx2_alias_desc *d)
{
    u32 old_sid = s->sid;
    if (!(s->flags & GFX2_SF_ALIAS)) return OS32_ERR_INVAL;
    if (s->scan_ref && gfx2_adapters[s->adapter].state == GFX2_AD_LOST_HELD)
        return OS32_ERR_BUSY;
    if ((s->state != GFX2_ST_IDLE && s->state != GFX2_ST_LOST) || !surf_done(s) ||
        s->map_as) return OS32_ERR_BUSY;
    surf_generation(s, s->gen + 1);
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++)
        for (u32 h = 0; h < 2; h++)
            if (gfx2_adapters[i].head[h].scan_sid == old_sid)
                gfx2_adapters[i].head[h].scan_sid = s->sid;
    surf_alias_shape(s, d);
    s->state = GFX2_ST_IDLE;
    return 0;
}

int gfx2_surf_destroy(struct gfx2_surf *s)
{
    struct gfx2_adapter *a = gfx2_adapter_get(s->adapter);
    if (s->flags & GFX2_SF_ALIAS) return OS32_ERR_INVAL; /* borrowed backing */
    if (s->flags & GFX2_SF_KEEP) return OS32_ERR_BUSY;
    if (s->scan_ref || !surf_done(s) ||
        ((s->pool == GFX2_POOL_VRAM || s->pool == GFX2_POOL_GART) &&
         a->state == GFX2_AD_LOST_HELD)) return OS32_ERR_BUSY;
    if (gfx2_unmap(s)) goto keep;
    if (s->pool != GFX2_POOL_SYSMEM && a->be->release(a->ctx, s)) goto keep;
    if (surf_backing_free(a, s)) goto keep;
    surf_clear(s);
    return 0;
keep:
    s->flags |= GFX2_SF_KEEP;
    /* C7 leaves map_* unchanged on IO; C15 must still find and poison the AS. */
    return OS32_ERR_BUSY;
}

/* Only a complete drain can rule out pending surfaces on all adapters. */
static bool sweep_needed;

bool gfx2_sweep_needed(void) { return sweep_needed; }
void gfx2_sweep_empty(void) { sweep_needed = false; }

int gfx2_surf_state_set(struct gfx2_surf *s, u32 st)
{
    u32 old = s->state;
    int ok = (old == GFX2_ST_LOST && st == GFX2_ST_CLOSING) ||
        (old == GFX2_ST_IDLE && (st == GFX2_ST_LOCKED_RO || st == GFX2_ST_LOCKED_RW || st == GFX2_ST_CLOSING)) ||
        ((old == GFX2_ST_LOCKED_RO || old == GFX2_ST_LOCKED_RW) && st == GFX2_ST_IDLE) ||
        (old >= GFX2_ST_IDLE && old <= GFX2_ST_CLOSING && st == GFX2_ST_LOST) ||
        (old >= GFX2_ST_IDLE && old <= GFX2_ST_LOST && st == GFX2_ST_QUAR);
    if (!ok) return OS32_ERR_INVAL;
    if (st == GFX2_ST_CLOSING || st == GFX2_ST_QUAR) sweep_needed = true;
    s->state = st;
    return 0;
}

void gfx2_scan_ref_get(struct gfx2_surf *s) { s->scan_ref++; }
void gfx2_scan_ref_put(struct gfx2_surf *s) { if (s->scan_ref) s->scan_ref--; }

void gfx2_scan_ref_swap(struct gfx2_adapter *a, u32 head, struct gfx2_surf *s)
{
    u32 old = a->head[head].scan_sid;
    if (s) gfx2_scan_ref_get(s);
    if (old) {
        struct gfx2_surf *prev = &gfx2_surfs[old & (GFX2_MAX_SURFACES - 1)];
        if (prev->sid == old && prev->state != GFX2_ST_FREE) gfx2_scan_ref_put(prev);
    }
    a->head[head].scan_sid = s ? s->sid : 0;
}

void gfx2_dirty_add(struct gfx2_surf *s, const struct gfx2_rect *r)
{
    /* Clip in 64 bits so arbitrary signed input cannot overflow. */
    long long x = r->x, y = r->y, right = x + r->w, bottom = y + r->h;
    if (r->w <= 0 || r->h <= 0) return;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > s->w) right = s->w;
    if (bottom > s->h) bottom = s->h;
    if (x >= right || y >= bottom) return;
    if (s->dirty.w && s->dirty.h) {
        if (s->dirty.x < x) x = s->dirty.x;
        if (s->dirty.y < y) y = s->dirty.y;
        if (s->dirty.x + s->dirty.w > right) right = s->dirty.x + s->dirty.w;
        if (s->dirty.y + s->dirty.h > bottom) bottom = s->dirty.y + s->dirty.h;
    }
    s->dirty = (struct gfx2_rect){(i32)x, (i32)y, (i32)(right-x), (i32)(bottom-y)};
}

void gfx2_closing_sweep(struct gfx2_adapter *a)
{
    if (!sweep_needed) return;
    for (u32 i = 0; i < GFX2_MAX_SURFACES; i++) {
        struct gfx2_surf *s = &gfx2_surfs[i];
        if (s->adapter == a->index && s->state == GFX2_ST_CLOSING &&
            !s->scan_ref && surf_done(s)) (void)gfx2_surf_destroy(s);
    }
    gfx2_quarantine_drain(a);
}

int gfx2_surface_create_ex(u32 adapter, const GFX2_SurfaceSpec *spec,
                           u32 *sid, GFX2_SurfaceLayout *layout)
{
    struct gfx2_caller c;
    struct gfx2_surf *s;
    struct gfx2_surf_layout result;
    int rc = gfx2_caller_get(&c);
    if (rc) return rc;
    struct gfx2_adapter *a = gfx2_adapter_get(adapter);
    if (!a || !spec || !sid || !layout) return OS32_ERR_INVAL;
    if (!(a->flags & GFX2_AF_ACTIVE)) return OS32_ERR_NOSYS;
    rc = gfx2_surf_new_ex(a, spec, c.owner, &s, &result);
    if (rc) return rc;
    *sid = s->sid;
    kmemcpy(layout, &result, sizeof(*layout));
    return 0;
}

int gfx2_surface_create(u32 adapter, u16 w, u16 h, u8 fmt, u8 pool, u8 usage, u32 *sid)
{
    struct gfx2_caller c;
    struct gfx2_adapter *a = gfx2_adapter_get(adapter);
    struct gfx2_surf *s;
    int rc = gfx2_caller_get(&c);
    if (rc) return rc;
    if (!a || !sid) return OS32_ERR_INVAL;
    if (!(a->flags & GFX2_AF_ACTIVE)) return OS32_ERR_NOSYS;
    rc = gfx2_surf_new(a, w, h, fmt, pool, usage, c.owner, &s);
    if (!rc) *sid = s->sid;
    return rc;
}

static int surf_release(struct gfx2_surf *s)
{
    if (s->scan_ref || !surf_done(s)) {
        (void)gfx2_surf_state_set(s, GFX2_ST_CLOSING);
        return 0;
    }
    return gfx2_surf_destroy(s);
}

void gfx2_shell_release(void)
{
    for (unsigned i = 0; i < GFX2_MAX_SURFACES; i++) {
        struct gfx2_surf *s = &gfx2_surfs[i];
        if (s->owner == LEDGER_OWNER_GSHELL && s->state != GFX2_ST_FREE &&
            s->state != GFX2_ST_CLOSING && s->state != GFX2_ST_QUAR)
            (void)surf_release(s);
    }
}

int gfx2_surface_free(u32 sid)
{
    struct gfx2_caller c;
    struct gfx2_surf *s;
    int rc = gfx2_caller_get(&c);
    if (rc) return rc;
    s = gfx2_surf_get(sid, c.owner, &rc);
    if (!s) return rc;
    if (s->flags & GFX2_SF_ALIAS) return OS32_ERR_INVAL;
    if (s->state == GFX2_ST_LOCKED_RO || s->state == GFX2_ST_LOCKED_RW) return OS32_ERR_BUSY;
    if (s->state == GFX2_ST_CLOSING || s->state == GFX2_ST_QUAR) return OS32_ERR_INVAL;
    return surf_release(s);
}

int gfx2_surface_free_ref(u32 a, u32 alloc_ag, u32 sid, u32 sg, u32 *gone)
{
    struct gfx2_surf *s = &gfx2_surfs[sid & (GFX2_MAX_SURFACES - 1)];
    struct gfx2_caller c;
    int rc;
    if (!gone) return OS32_ERR_INVAL;
    rc = gfx2_caller_get(&c);
    if (rc) return rc;
    *gone = 1;
    if (!sid || s->sid != sid || s->state == GFX2_ST_FREE ||
        s->state == GFX2_ST_CLOSING || s->state == GFX2_ST_QUAR) return OS32_ERR_STALE;
    *gone = 0;
    if (s->flags & GFX2_SF_ALIAS) return OS32_ERR_INVAL;
    if (s->gen != sg || s->adapter != a || s->alloc_ag != alloc_ag) return OS32_ERR_STALE;
    if (s->owner != c.owner) return OS32_ERR_BUSY;
    if (s->state == GFX2_ST_LOCKED_RO || s->state == GFX2_ST_LOCKED_RW) return OS32_ERR_BUSY;
    rc = surf_release(s);
    if (!rc) *gone = 1;
    return rc;
}

int gfx2_surface_desc(u32 sid, GFX2_SurfaceDesc *out)
{
    struct gfx2_caller c;
    struct gfx2_surf *s;
    int rc = gfx2_caller_get(&c);
    if (rc) return rc;
    if (!out) return OS32_ERR_INVAL;
    s = gfx2_surf_get(sid, c.owner, &rc);
    if (!s) return rc;
    if (s->role == GFX2_ROLE_DRAW) {
        struct gfx2_binding *b;
        rc = gfx2_binding_get(gfx2_adapter_get(s->adapter), s->head, &b);
        if (rc) return rc;
    }
    *out = (GFX2_SurfaceDesc){s->sid, s->gen, s->w, s->h, s->fmt, s->pool,
        s->usage, s->tiling, s->pitch, s->bytes, s->gpu_off, s->state};
    return 0;
}

struct gfx2_surf *gfx2_find_alias(u32 adapter, u32 head, u32 role)
{
    for (u32 i = 0; i < GFX2_MAX_SURFACES; i++) {
        struct gfx2_surf *s = &gfx2_surfs[i];
        if (s->state != GFX2_ST_QUAR && (s->flags & GFX2_SF_ALIAS) && s->adapter == adapter && s->head == head && s->role == role) {
            return s;
        }
    }
    return NULL;
}

int gfx2_screen_surface(u32 adapter, u32 head, u32 role, u32 *sid)
{
    struct gfx2_caller c;
    struct gfx2_adapter *a = gfx2_adapter_get(adapter);
    int rc = gfx2_caller_get(&c);
    if (rc) return rc;
    if (!a || !sid || head >= a->heads ||
        (role != GFX2_ROLE_DISPLAY && role != GFX2_ROLE_CLIENT && role != GFX2_ROLE_DRAW)) return OS32_ERR_INVAL;
    if (!(a->flags & GFX2_AF_ACTIVE)) return OS32_ERR_NOSYS;
    if (c.app_id != gfx_screen_owner()) return OS32_ERR_BUSY;
    if (role == GFX2_ROLE_DRAW) {
        struct gfx2_binding *b = &a->head[head].binding;
        if (a->state != GFX2_AD_OK) return OS32_ERR_STALE;
        if (b->alias) {
            rc = gfx2_binding_get(a, head, &b);
            if (rc) return rc;
        } else {
            GFX2_ModeInfo mode;
            if (!a->v1->native_ops || !a->head[head].mode_id ||
                gfx2_mode_find(a, head, a->head[head].mode_id, &mode)) return OS32_ERR_NOSYS;
            rc = gfx2_bind_draw(a, head, &mode);
            if (rc) return rc;
        }
        *sid = b->alias->sid;
        return 0;
    }
    struct gfx2_surf *s = gfx2_find_alias(adapter, head, role);
    if (!s) return OS32_ERR_INVAL;
    *sid = s->sid;
    return 0;
}
