/* D4 §5 host peers. The planes, their sid lookup, fence waits, transfers and
 * snapshot storage allocation use product code. Consumer callbacks stay in
 * the fixture until 4b, 5c and 6e supply the shared video interface. */
#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start

enum { READ = GFX2_CPU_R, WRITE = GFX2_CPU_W };
static struct gfx2_adapter *adapter;
static u32 sid[3], completed, wait_log[8], wait_count, reader_checks;
static int writer_fault;
struct hold { u32 sid, access; };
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

/* Resolve even a lifetime-only plane. Only the caller's named hold may be
 * excluded. A distinct live reader of the same backing still conflicts. */
static int resolve(u32 ref, u32 gen, u32 access, const struct hold *own)
{
    int rc;
    struct gfx2_surf *s = gfx2_surf_get(ref, app.owner, &rc);
    if (!s) return rc;
    if (s->gen != gen) return OS32_ERR_STALE;
    for (unsigned i = 0; i < 12; i++) {
        if (&holds[i] == own || holds[i].sid != ref) continue;
        if (access && holds[i].access && ((access | holds[i].access) & WRITE))
            return OS32_ERR_BUSY;
    }
    return 0;
}

static int transfer(u32 ref, int write, u8 *value)
{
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
    holds[0] = (struct hold){sid[0], READ};
    holds[1] = (struct hold){sid[0], READ};
    s->last_write = 5;
    s->last_read = 8;
    if (resolve(sid[0], s->gen, WRITE, &holds[0]) != OS32_ERR_BUSY) return 11;
    holds[1] = (struct hold){0};
    if (resolve(sid[0], s->gen, WRITE, &holds[0]) ||
        resolve(sid[0], s->gen + 1, 0, NULL) != OS32_ERR_STALE) return 12;
    if (gfx2_surf_quiesce(s, 10) || wait_count != 2 || wait_log[0] != 5 || wait_log[1] != 8 ||
        s->last_write != 5 || s->last_read != 8) return 13;

    holds[1] = (struct hold){sid[1], READ};
    holds[2] = (struct hold){sid[2], WRITE};
    s->last_write = 9;
    s->last_read = adapter->fence.issued = 10;
    writer_fault = 1;
    int rc = gfx2_fence_wait_k(adapter, s->last_write, 10);
    if (!rc) {
        reader_checks++;
        rc = gfx2_fence_wait_k(adapter, s->last_read, 10);
    }
    u8 pixel = 0;
    if (!rc) rc = transfer(sid[1], 0, &pixel);
    if (!rc) rc = transfer(sid[2], 1, &pixel);
    for (int i = 2; i >= 0; i--) release_hold(&holds[i]);
    if (rc != OS32_ERR_IO || wait_count != 3 || reader_checks || release_count != 3 ||
        release_order[0] != sid[2] || release_order[1] != sid[1] || release_order[2] != sid[0])
        return 14;
    gfx2_adapter_recovered(adapter);
    writer_fault = 0;
    return 0;
}

/* Snapshot pages are identified by their actual OS32 heap offset. The device
 * commits synchronously. Inject a failure only at return of the retired page. */
struct image { u32 off; u8 pixel; struct hold *hold; };
static struct gfx2_heap heap;
static u32 pending, retried, sequence, retry_at, alloc_at, display_refs;
static struct image *display;

static int snapshot(struct image *image, struct hold *h, u32 ref)
{
    if (pending) {
        if (gfx2_heap_free(&heap, pending)) return OS32_ERR_IO;
        retried = pending;
        pending = 0;
        retry_at = ++sequence;
    }
    alloc_at = ++sequence;
    if (gfx2_heap_alloc(&heap, PAGE_SIZE, PAGE_SIZE, &image->off)) return OS32_ERR_NOSPC;
    *h = (struct hold){ref, READ};
    image->hold = h;
    int rc = transfer(ref, 0, &image->pixel);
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
        pending = old->off;
        return OS32_ERR_IO;
    }
    return gfx2_heap_free(&heap, old->off);
}
static int shown(void)
{
    if (!display) return -1;
    display_refs++;
    return display->pixel;
}

static int exchange(int off)
{
    struct image old, newer, later;
    u8 pixel = 0x31;
    int rc;
    struct gfx2_surf *s = gfx2_surf_get(sid[1], app.owner, &rc);
    release_count = display_refs = retry_at = alloc_at = retried = 0;
    if (!s || gfx2_heap_init(&heap, PAGE_SIZE, 4 * PAGE_SIZE) ||
        transfer(sid[1], 1, &pixel) || snapshot(&old, &holds[0], sid[1]) || commit(&old, 0))
        return 20;
    pixel = 0x92;
    if (resolve(sid[1], s->gen, WRITE, NULL) || transfer(sid[1], 1, &pixel) ||
        shown() != 0x31 || !holds[0].sid) return 21;
    if (!off && snapshot(&newer, &holds[1], sid[1])) return 20;
    if (commit(off ? NULL : &newer, 1) != OS32_ERR_IO ||
        shown() != (off ? -1 : 0x92) || display_refs != (off ? 1u : 2u)) return 22;
    if (release_count != 1 || holds[0].sid || release_order[0] != sid[1]) return 23;
    if (snapshot(&later, &holds[2], sid[1]) || retried != old.off || !retry_at ||
        retry_at >= alloc_at || pending) return 24;
    if (commit(&later, 0) || commit(NULL, 0)) return 20;
    return 0;
}

enum group { CURRENT, CANDIDATE, SUSPENDED, ISOLATED, GROUP_COUNT };
struct group_state {
    struct image image;
    unsigned held, restorable, stop, drop, release;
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
static int owner_drain(void)
{
    int rc = 0;
    for (int i = 0; i < GROUP_COUNT; i++) {
        struct group_state *g = &groups[i];
        if (!g->held) continue;
        if (i == ISOLATED) { rc = OS32_ERR_IO; continue; }
        g->restorable = 0;
        g->stop++;
        if (gfx2_heap_free(&heap, g->image.off)) return OS32_ERR_INVAL;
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

static int suspended(void)
{
    consumer_registered = 1;
    release_count = 0;
    if (gfx2_heap_init(&heap, PAGE_SIZE, 4 * PAGE_SIZE)) return 30;
    for (int i = 0; i < GROUP_COUNT; i++) {
        struct group_state *g = &groups[i];
        if (snapshot(&g->image, &holds[i], sid[1])) return 30;
        g->held = 1;
    }
    if (commit(&groups[SUSPENDED].image, 0)) return 30;
    groups[SUSPENDED].restorable = 1;
    display = &groups[CURRENT].image;
    if (restore_parent(1) != OS32_ERR_IO || restore_refs != 1) return 30;
    if (owner_drain() != OS32_ERR_IO) return 30;
    for (int i = 0; i < ISOLATED; i++)
        if (groups[i].held || groups[i].stop != 1 || groups[i].drop != 1 ||
            groups[i].release != 1) return 31;
    if (restore_parent(0) != OS32_ERR_NOTFOUND || restore_refs != 1) return 32;
    if (!groups[ISOLATED].held || groups[ISOLATED].stop || groups[ISOLATED].drop ||
        groups[ISOLATED].release || unregister_consumer() != OS32_ERR_BUSY ||
        !consumer_registered) return 33;
    if (gfx2_heap_free(&heap, groups[ISOLATED].image.off)) return 33;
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
    for (unsigned i = 0; i < 3; i++)
        if (gfx2_surface_create(adapter->index, 1, 1, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                GFX2_USE_RENDER2D, &sid[i])) return 10;
    int rc = mpeg();
    if (!rc) rc = exchange(0);
    if (!rc) rc = exchange(1);
    if (!rc) rc = suspended();
    if (rc) return rc;
    /* The product surface is held by the peer after snapshot acquisition.
     * 4b must make the public free see this hold. Measure the missing bridge. */
    struct image held;
    if (snapshot(&held, &holds[0], sid[1])) return 20;
    rc = gfx2_surface_free(sid[1]);
    return rc == OS32_ERR_BUSY ? 0 : rc == 0 ? 40 : 41;
}
void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(cases()));
    __builtin_unreachable();
}
