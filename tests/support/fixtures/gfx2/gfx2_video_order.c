/* D4 §5 host peers. The planes, their sid lookup, fence waits, transfers and
 * snapshot storage allocation use product code. Consumer callbacks stay in
 * the fixture until 4b, 5c and 6e supply the shared video interface. */
#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start

enum { READ = GFX2_CPU_R, WRITE = GFX2_CPU_W };
static struct gfx2_adapter *adapter;
static u32 sid[4], completed, wait_log[8], wait_count, reader_reads, transfers;
static int writer_fault;
struct hold {
    u32 sid, gen, owner, as_gen, adapter_gen, backing, access;
    const struct addrspace *as;
};
static struct hold holds[12];
static u32 release_order[12], release_count;

static int state(void *ctx, u32 *done, u32 *failed)
{
    *done = completed;
    *failed = 0;
    return 0;
}
static int wait(void *ctx, u32 f, u32 dl)
{
    wait_log[wait_count++] = f;
    if (writer_fault) return OS32_ERR_IO;
    completed = f;
    return 0;
}

static struct hold plane_hold(const struct gfx2_surf *s, u32 access)
{
    return (struct hold){.sid = s->sid, .gen = s->gen, .owner = app.owner,
        .as_gen = app.generation, .adapter_gen = adapter->gen, .as = &app,
        .backing = s->sys_pfn, .access = access};
}

/* Resolve even a lifetime-only plane. Only the caller's named hold may be
 * excluded. A distinct live reader of the same backing still conflicts. */
static int resolve(u32 ref, u32 gen, u32 access, const struct hold *own)
{
    int rc;
    struct gfx2_surf *s = gfx2_surf_get(ref, app.owner, &rc);
    if (!s) return rc;
    if (s->gen != gen) return OS32_ERR_STALE;
    struct hold plane = plane_hold(s, access);
    for (unsigned i = 0; i < 12; i++) {
        const struct hold *h = &holds[i];
        if (h->backing != plane.backing) continue;
        if (h == own && h->sid == plane.sid && h->gen == plane.gen &&
            h->owner == plane.owner && h->as == plane.as && h->as_gen == plane.as_gen &&
            h->adapter_gen == plane.adapter_gen) continue;
        if (access && h->access && ((access | h->access) & WRITE))
            return OS32_ERR_BUSY;
    }
    return 0;
}

static int transfer(u32 ref, int write, u8 *value)
{
    transfers++;
    u32 done, fence;
    GFX2_Op op = {.op = write ? GFX2_OP_HOSTDATA : GFX2_OP_READBACK,
                  .data = (uptr)value, .pitch = 1};
    if (write) {
        op.dst = ref;
        op.dw = op.dh = 1;
    } else {
        op.src = ref;
        op.sw = op.sh = 1;
    }
    int rc = gfx2_submit(adapter->index, &op, 1, adapter->gen, &done, &fence);
    return rc ? rc : done == 1 ? 0 : OS32_ERR_IO;
}

static u32 reader_fence(const struct gfx2_surf *s)
{
    reader_reads++;
    return s->last_read;
}

static void release_hold(struct hold *h)
{
    release_order[release_count++] = h->sid;
    *h = (struct hold){0};
}

static int mpeg(void)
{
    int lookup;
    struct gfx2_surf *s = gfx2_surf_get(sid[0], app.owner, &lookup);
    if (!s) return 10;
    struct gfx2_surf *alias = gfx2_surf_get(sid[3], app.owner, &lookup);
    struct gfx2_surf *source = gfx2_surf_get(sid[1], app.owner, &lookup);
    struct gfx2_surf *destination = gfx2_surf_get(sid[2], app.owner, &lookup);
    if (!alias || !source || !destination) return 10;
    /* Model a second Ref on the same physical backing for resolution only. */
    u32 alias_pfn = alias->sys_pfn;
    alias->sys_pfn = s->sys_pfn;
    holds[0] = plane_hold(s, READ);
    holds[1] = plane_hold(alias, READ);
    s->last_write = 5;
    s->last_read = 8;
    if (resolve(sid[0], s->gen, READ, &holds[0]) ||
        resolve(sid[0], s->gen, WRITE, &holds[0]) != OS32_ERR_BUSY) return 11;
    holds[0] = (struct hold){0};
    if (resolve(sid[0], s->gen, WRITE, &holds[1]) != OS32_ERR_BUSY) return 15;
    alias->sys_pfn = alias_pfn;
    holds[1] = (struct hold){0};
    holds[0] = plane_hold(s, READ);
    if (resolve(sid[0], s->gen, WRITE, &holds[0]) ||
        resolve(sid[0], s->gen + 1, 0, NULL) != OS32_ERR_STALE) return 12;
    holds[0].owner++;
    if (resolve(sid[0], s->gen, WRITE, &holds[0]) != OS32_ERR_BUSY) return 15;
    holds[0] = plane_hold(s, READ);
    holds[0].as_gen++;
    if (resolve(sid[0], s->gen, WRITE, &holds[0]) != OS32_ERR_BUSY) return 15;
    holds[0] = plane_hold(s, READ);
    holds[0].gen++;
    if (resolve(sid[0], s->gen, WRITE, &holds[0]) != OS32_ERR_BUSY) return 15;
    holds[0] = plane_hold(s, READ);
    holds[0].adapter_gen++;
    if (resolve(sid[0], s->gen, WRITE, &holds[0]) != OS32_ERR_BUSY) return 15;
    holds[0] = plane_hold(s, READ);
    if (gfx2_surf_quiesce(s, 10) || wait_count != 2 || wait_log[0] != 5 || wait_log[1] != 8 ||
        s->last_write != 5 || s->last_read != 8) return 13;

    holds[1] = plane_hold(source, READ);
    holds[2] = plane_hold(destination, WRITE);
    s->last_write = 9;
    s->last_read = adapter->fence.issued = 10;
    writer_fault = 1;
    int rc = gfx2_fence_wait_k(adapter, s->last_write, 10);
    int stop_reason = rc;
    if (!rc) rc = gfx2_fence_wait_k(adapter, reader_fence(s), 10);
    u8 pixel = 0;
    if (!rc) rc = transfer(sid[1], 0, &pixel);
    if (!rc) rc = transfer(sid[2], 1, &pixel);
    for (int i = 2; i >= 0; i--) release_hold(&holds[i]);
    if (stop_reason != OS32_ERR_IO || rc != stop_reason || wait_count != 3 || wait_log[2] != 9 ||
        reader_reads || transfers || release_count != 3 ||
        release_order[0] != sid[2] || release_order[1] != sid[1] || release_order[2] != sid[0])
        return 14;
    gfx2_adapter_recovered(adapter);
    writer_fault = 0;
    return 0;
}

/* Separate heaps stand in for the two allocation owners. Record the range at
 * the return boundary, where the ledger would receive owner, pfn and count. */
enum { LAYER_OWNER = 19, OTHER_OWNER = 23 };
struct page_range { u32 owner, pfn, n; };
struct image { struct page_range pages; u8 pixel; struct hold *hold; };
static struct gfx2_heap layer_heap, other_heap;
static struct page_range pending, retried;
static u32 retries, sequence, retry_at, alloc_at, display_refs;
static struct image *display;

static int init_heaps(void)
{
    int rc = gfx2_heap_init(&layer_heap, PAGE_SIZE, 8 * PAGE_SIZE);
    return rc ? rc : gfx2_heap_init(&other_heap, 9 * PAGE_SIZE, 8 * PAGE_SIZE);
}

static int return_pages(struct page_range pages, int retry)
{
    if (retry) {
        retried = pages;
        retries++;
        retry_at = ++sequence;
    }
    struct gfx2_heap *heap = pages.owner == LAYER_OWNER ? &layer_heap : &other_heap;
    u32 off = pages.pfn * PAGE_SIZE;
    for (u32 i = 0; i < heap->n; i++) {
        if (heap->blk[i].off == off && heap->blk[i].used &&
            heap->blk[i].bytes == pages.n * PAGE_SIZE)
            return gfx2_heap_free(heap, off);
    }
    return OS32_ERR_INVAL;
}

static int retry_return(u32 owner)
{
    if (pending.n && pending.owner == owner) {
        struct page_range pages = pending;
        if (return_pages(pages, 1)) return OS32_ERR_IO;
        pending = (struct page_range){0};
    }
    return 0;
}

static int snapshot(struct image *image, struct hold *h, u32 ref, u32 owner)
{
    int rc;
    struct gfx2_surf *s = gfx2_surf_get(ref, app.owner, &rc);
    if (!s) return rc;
    if (retry_return(owner)) return OS32_ERR_IO;
    u32 off;
    const u32 n = 2;
    struct gfx2_heap *heap = owner == LAYER_OWNER ? &layer_heap : &other_heap;
    alloc_at = ++sequence;
    if (gfx2_heap_alloc(heap, n * PAGE_SIZE, PAGE_SIZE, &off)) return OS32_ERR_NOSPC;
    image->pages = (struct page_range){owner, off / PAGE_SIZE, n};
    *h = plane_hold(s, READ);
    image->hold = h;
    rc = transfer(ref, 0, &image->pixel);
    if (!rc) h->access = 0;
    return rc;
}
static int commit(struct image *next, int drop_fails)
{
    struct image *old = display;
    display = next;
    if (!old) return 0;
    release_hold(old->hold);
    if (drop_fails) {
        pending = old->pages;
        return OS32_ERR_IO;
    }
    return return_pages(old->pages, 0);
}
static int shown(void)
{
    if (!display) return -1;
    display_refs++;
    return display->pixel;
}

static int exchange(int off)
{
    struct image old, newer, other, later;
    u8 pixel = 0x31;
    int rc;
    struct gfx2_surf *s = gfx2_surf_get(sid[1], app.owner, &rc);
    release_count = display_refs = retries = retry_at = alloc_at = 0;
    if (!s || init_heaps() || transfer(sid[1], 1, &pixel) ||
        snapshot(&old, &holds[0], sid[1], LAYER_OWNER) || commit(&old, 0))
        return 20;
    pixel = 0x92;
    if (resolve(sid[1], s->gen, WRITE, NULL) || transfer(sid[1], 1, &pixel) ||
        shown() != 0x31 || !holds[0].sid) return 21;
    if (!off && snapshot(&newer, &holds[1], sid[1], LAYER_OWNER)) return 20;
    if (commit(off ? NULL : &newer, 1) != OS32_ERR_IO ||
        shown() != (off ? -1 : 0x92) || display_refs != (off ? 1u : 2u)) return 22;
    if (release_count != 1 || holds[0].sid || release_order[0] != sid[1]) return 23;
    if (snapshot(&other, &holds[3], sid[1], OTHER_OWNER) || retries || !pending.n) return 24;
    u32 other_alloc = alloc_at;
    if (snapshot(&later, &holds[2], sid[1], LAYER_OWNER) || retries != 1 ||
        retried.owner != old.pages.owner || retried.pfn != old.pages.pfn || retried.n != old.pages.n ||
        retry_at <= other_alloc || retry_at >= alloc_at || pending.n) return 24;
    if (return_pages(other.pages, 0)) return 20;
    release_hold(other.hold);
    if (commit(&later, 0) || commit(NULL, 0)) return 20;
    return 0;
}

enum group { CURRENT, CANDIDATE, SUSPENDED, ISOLATED, UNRELATED, GROUP_COUNT };
struct group_state {
    struct image image;
    unsigned held, restorable, restorable_at_stop, stop, drop, release;
};
static struct group_state groups[GROUP_COUNT];
static int consumer_registered;

static int unregister_consumer(void)
{
    for (int i = 0; i < GROUP_COUNT; i++)
        if (groups[i].held) return OS32_ERR_BUSY;
    consumer_registered = 0;
    return 0;
}
static void stop_group(struct group_state *g)
{
    g->stop++;
    g->restorable_at_stop = g->restorable;
}

static int owner_drain(u32 owner)
{
    int rc = 0;
    for (int i = 0; i < GROUP_COUNT; i++) {
        struct group_state *g = &groups[i];
        if (!g->held) continue;
        if (g->image.hold->owner != owner && g->image.pages.owner != owner) continue;
        if (i == ISOLATED) { rc = OS32_ERR_IO; continue; }
        g->restorable = 0;
        stop_group(g);
        if (return_pages(g->image.pages, 0)) return OS32_ERR_INVAL;
        g->drop++;
        release_hold(g->image.hold);
        g->release++;
        g->held = 0;
    }
    return rc;
}

static unsigned restore_refs;
static int restore_parent(int fail)
{
    if (!groups[SUSPENDED].restorable) return OS32_ERR_NOTFOUND;
    restore_refs++;
    if (fail) return OS32_ERR_IO;
    return commit(&groups[SUSPENDED].image, 0);
}

static int suspended(u32 other_sid)
{
    consumer_registered = 1;
    release_count = 0;
    if (init_heaps()) return 30;
    const u32 draining_owner = LAYER_OWNER;
    const u32 surface_owner = app.owner;
    /* The surface-only match uses a real surface of the draining owner. */
    const u32 refs[GROUP_COUNT] = {other_sid, sid[1], sid[1], other_sid, sid[1]};
    const u32 owners[GROUP_COUNT] = {OTHER_OWNER, LAYER_OWNER, LAYER_OWNER, OTHER_OWNER, OTHER_OWNER};
    for (int i = 0; i < GROUP_COUNT; i++) {
        struct group_state *g = &groups[i];
        app.owner = refs[i] == other_sid ? draining_owner : surface_owner;
        int rc = snapshot(&g->image, &holds[i], refs[i], owners[i]);
        app.owner = surface_owner;
        if (rc) return 30;
        g->held = 1;
    }
    if (commit(&groups[SUSPENDED].image, 0)) return 30;
    groups[SUSPENDED].restorable = 1;
    display = &groups[CURRENT].image;
    if (restore_parent(1) != OS32_ERR_IO || restore_refs != 1) return 30;
    if (owner_drain(draining_owner) != OS32_ERR_IO) return 30;
    for (int i = 0; i < ISOLATED; i++)
        if (groups[i].held || groups[i].stop != 1 || groups[i].drop != 1 ||
            groups[i].release != 1) return 31;
    if (groups[SUSPENDED].restorable_at_stop || restore_parent(0) != OS32_ERR_NOTFOUND ||
        restore_refs != 1) return 32;
    if (!groups[UNRELATED].held || groups[UNRELATED].stop || groups[UNRELATED].drop ||
        groups[UNRELATED].release) return 34;
    if (return_pages(groups[UNRELATED].image.pages, 0)) return 34;
    release_hold(groups[UNRELATED].image.hold);
    groups[UNRELATED].held = 0;
    if (!groups[ISOLATED].held || groups[ISOLATED].stop || groups[ISOLATED].drop ||
        groups[ISOLATED].release || unregister_consumer() != OS32_ERR_BUSY ||
        !consumer_registered) return 33;
    if (return_pages(groups[ISOLATED].image.pages, 0)) return 33;
    release_hold(groups[ISOLATED].image.hold);
    groups[ISOLATED].held = 0;
    display = NULL;
    return unregister_consumer() || consumer_registered ? 33 : 0;
}

static int cases(void)
{
    if (gfx2_adapter_register(display_provider_for(&v1), GFX2_AF_ACTIVE)) return 10;
    adapter = gfx2_active();
    static GfxBackendV2 be;
    be = *adapter->be;
    be.fence_state = state;
    be.fence_wait = wait;
    adapter->be = &be;
    fd = host_call(356, (uptr)"video-order", 0);
    if (fd < 0 || host_call(93, fd, PAGES * PAGE_SIZE) || map_pages(PHYS, PAGES * PAGE_SIZE, 0))
        return 10;
    for (unsigned i = 0; i < sizeof(sid) / sizeof(sid[0]); i++)
        if (gfx2_surface_create(adapter->index, 1, 1, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                GFX2_USE_RENDER2D, &sid[i])) return 10;
    const u32 surface_owner = app.owner;
    u32 other_sid;
    app.owner = LAYER_OWNER;
    int rc = gfx2_surface_create(adapter->index, 1, 1, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                 GFX2_USE_RENDER2D, &other_sid);
    app.owner = surface_owner;
    if (rc) return 10;
    rc = mpeg();
    if (!rc) rc = exchange(0);
    if (!rc) rc = exchange(1);
    if (!rc) rc = suspended(other_sid);
    if (rc) return rc;
    /* The product surface is held by the peer after snapshot acquisition.
     * 4b must make the public free see this hold. Measure the missing bridge. */
    struct image held;
    if (snapshot(&held, &holds[0], sid[2], LAYER_OWNER)) return 20;
    release_hold(held.hold);
    if (return_pages(held.pages, 0) || gfx2_surface_free(sid[2])) return 42;

    if (snapshot(&held, &holds[0], sid[1], LAYER_OWNER)) return 20;
    rc = gfx2_surface_free(sid[1]);
    release_hold(held.hold);
    if (return_pages(held.pages, 0)) return 20;
    if (!rc) return 40;
    if (rc != OS32_ERR_BUSY) return 41;
    return gfx2_surface_free(sid[1]) ? 42 : 0;
}
void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(cases()));
    __builtin_unreachable();
}
