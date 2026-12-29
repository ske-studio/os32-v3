#include "memmap.h"
/* D4 §5. Exercise the product planner with real SYSMEM surfaces. */
#include "types.h"
static unsigned int irq_save(void) { return 0; }
static void irq_restore(unsigned int f) {}
static void _stop(void) { __builtin_trap(); }
#define IO_H
#include "sys/kern/mm/pgalloc.c"
#include "pgalloc_host_fixture.h"
int paging_boot_context(void) { return 1; }

#define GFX2_REAL_PGALLOC
#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start
#include "video.h"

static u32 probes, limit = 0x31000, allocations, waits;
static const u32 addresses[] = {0x10001, 0x10009, 0x10011, 0x20002, 0x20007, 0x30ff7, 0x30ffe};

int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{
    u32 va = (uptr)src, i = probes++;
    return c->origin == CALLER_USER && c->as == &app && c->owner == app.owner &&
           i < 7 && va == addresses[i] && len == (i < 3 ? 3 : 2) && va + len <= limit;
}

int __real_pgalloc_alloc_n_owner(u32, int, u32, u32, u32, u32 *);
int __wrap_pgalloc_alloc_n_owner(u32 owner, int n, u32 first, u32 end, u32 flags, u32 *pfn)
{
    allocations++;
    return __real_pgalloc_alloc_n_owner(owner, n, first, end, flags, pfn);
}

static u32 resolutions, begins, drops, freed_owner, freed_pfn, freed_pages;
static struct gfx2_surf *planes[3];

int __real_pgalloc_free_n_owner(u32, u32, int);
int __wrap_pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    drops++;
    freed_owner = owner;
    freed_pfn = pfn;
    freed_pages = n;
    return __real_pgalloc_free_n_owner(owner, pfn, n);
}

int __real_video_plan_input(u32, u32, const struct caller_access *, const GFX2_VideoFrame *,
                            struct video_plan *);
int __wrap_video_plan_input(u32 a, u32 ag, const struct caller_access *caller,
                            const GFX2_VideoFrame *f, struct video_plan *p)
{
    resolutions++;
    return __real_video_plan_input(a, ag, caller, f, p);
}

int __real_video_begin(struct gfx2_surf *, u32);
int __wrap_video_begin(struct gfx2_surf *s, u32 access)
{
    begins++;
    return __real_video_begin(s, access);
}

static void paint(u8 value)
{
    for (u32 i = 0; i < 3; i++) {
        struct gfx2_surf *s = planes[i];
        for (u32 y = 0; y < s->h; y++)
            kmemset(s->kva + y * s->pitch, value, s->w);
    }
}

static int wait(void *ctx, u32 f, u32 dl)
{
    if (f != 1 || dl != GFX2_VIDEO_DL_US) return OS32_ERR_IO;
    waits++;
    paint(93);
    return 0;
}

static int state(void *ctx, u32 *completed, u32 *failed)
{
    *completed = waits;
    *failed = 0;
    return 0;
}

static int packed(const struct video_read_view *v, u8 value)
{
    if (v->fmt != GFX2_VIDEO_FMT_I420 || v->w != 3 || v->h != 3 || v->n != 3 ||
        v->alloc_owner != LEDGER_OWNER_KERNEL || v->npages != 1 ||
        v->snapshot[0] != (u8 *)P2V(v->pfn * PAGE_SIZE)) return 0;
    const u8 *p = v->snapshot[0];
    for (u32 i = 0; i < 3; i++) {
        u32 size = i ? 2 : 3;
        if (v->pitch[i] != size || v->snapshot[i] != p || v->live[i].s != planes[i]) return 0;
        for (u32 j = 0; j < size * size; j++)
            if (*p++ != value) return 0;
    }
    return 1;
}

static int filled(const struct video_read_view *v, u8 value)
{
    for (u32 i = 0; i < sizeof(*v); i++)
        if (((const u8 *)v)[i] != value) return 0;
    return 1;
}

static int drop(struct video_read_view *v)
{
    u32 pfn = v->pfn, n = v->npages;
    drops = 0;
    return !video_drop_snapshot(v) && filled(v, 0) && !video_drop_snapshot(v) &&
           drops == 1 && freed_owner == LEDGER_OWNER_KERNEL && freed_pfn == pfn && freed_pages == n;
}

static int snapshots(struct video_request *req)
{
    struct video_read_view first, second, sentinel;
    struct video_plan p;
    GFX2_VideoFrame *f = &req->cmd.upload.f;
    u32 a = req->a, ag = req->ag, owner = LEDGER_OWNER_KERNEL;
    kmemset(&sentinel, 0xa5, sizeof(sentinel));
    f->fmt = 0;
    if (video_snapshot(a, ag, &req->caller, f, owner, &sentinel) != OS32_ERR_INVAL ||
        allocations || !filled(&sentinel, 0xa5)) return 23;
    u32 sid;
    GFX2_SurfaceDesc desc;
    if (gfx2_surface_create(a, 2, 2, GFX2_FMT_RGB565, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &sid) || gfx2_surface_desc(sid, &desc)) return 10;
    GFX2_VideoFrame nv12 = *f;
    nv12.fmt = GFX2_VIDEO_FMT_NV12;
    nv12.p[1] = (GFX2_VideoRef){sid, desc.gen};
    nv12.p[2] = (GFX2_VideoRef){0};
    if (video_snapshot(a, ag, &req->caller, &nv12, owner, &first) || first.n != 2) return 23;
    if (!drop(&first)) return 28;
    nv12.p[2] = f->p[2];
    allocations = 0;
    if (video_snapshot(a, ag, &req->caller, &nv12, owner, &sentinel) != OS32_ERR_INVAL ||
        allocations || !filled(&sentinel, 0xa5)) return 23;
    /* The unused Ref must also precede the adapter generation check on upload. */
    struct video_request upload = *req;
    upload.cmd.upload.f = nv12;
    upload.ag++;
    if (video_plan(&upload, &p) != OS32_ERR_INVAL) return 21;
    if (gfx2_surface_free(sid) || gfx2_surface_desc(sid, &desc) != OS32_ERR_STALE) return 27;

    f->fmt = GFX2_VIDEO_FMT_I420;
    paint(17);
    resolutions = begins = 0;
    if (video_snapshot(a, ag, &req->caller, f, owner, &first) || !packed(&first, 93) ||
        waits != 1 || begins != 3 || resolutions != 1) return 24;
    paint(42);
    if (video_plan_input(a, ag, &req->caller, f, &p)) return 25;
    for (u32 i = 0; i < p.n; i++)
        if (video_begin(p.plane[i].s, GFX2_CPU_R)) return 25;
    resolutions = begins = 0;
    if (video_snapshot_fill(&p, f, owner, &second) || begins || resolutions ||
        !packed(&second, 42) || !packed(&first, 93)) return 25;
    for (u32 i = 0; i < p.n; i++)
        gfx2_cpu_end(p.plane[i].s, GFX2_CPU_R, NULL);
    if (video_snapshot(a, ag, &req->caller, f, owner, &sentinel) != OS32_ERR_NOSPC ||
        !filled(&sentinel, 0xa5)) return 26;
    planes[2]->flags = GFX2_SF_KEEP;
    allocations = 0;
    if (video_snapshot(a, ag, &req->caller, f, owner, &sentinel) != OS32_ERR_NOSYS ||
        allocations || !filled(&sentinel, 0xa5)) return 29;
    planes[2]->flags = 0;
    for (u32 i = 0; i < 3; i++)
        if (gfx2_surface_free(f->p[i].sid) ||
            gfx2_surface_desc(f->p[i].sid, &desc) != OS32_ERR_STALE) return 27;
    if (!packed(&first, 93) || !packed(&second, 42)) return 27;
    if (!drop(&first) || !drop(&second)) return 28;
    return 0;
}

static int plan(const struct video_request *req, struct video_plan *p)
{
    probes = 0;
    return video_plan(req, p);
}

static int cases(void)
{
    /* Three surfaces and two packed copies exhaust the executable arena. */
    u32 owner;
    host_pool_boot((MEM_PHYS_EXEC_FLOOR + 5 * PAGE_SIZE) / 1024);
    if (!ledger_owner_new(LEDGER_KIND_AS, 1, "video", &owner)) return 10;
    app.owner = owner;
    if (gfx2_adapter_register(display_provider_for(&v1), GFX2_AF_ACTIVE)) return 10;
    struct gfx2_adapter *a = gfx2_active();
    static GfxBackendV2 be;
    be = *a->be;
    be.fence_wait = wait;
    be.fence_state = state;
    a->be = &be;
    fd = host_call(356, (uptr)"video-order", 0);
    if (fd < 0 || host_call(93, fd, PAGES * PAGE_SIZE) || map_pages(MEM_PHYS_EXEC_FLOOR, 5 * PAGE_SIZE, 0))
        return 10;
    struct video_request req = {
        .a = a->index, .ag = a->gen, .code = GFX2_EXT_VIDEO_UPLOAD,
        .caller = {.origin = CALLER_USER, .owner = app.owner, .as = &app},
        .cmd.upload = {.check = 1, .f = {.fmt = GFX2_VIDEO_FMT_I420, .w = 3, .h = 3},
                       .in = {{0x10000, 1, 8, 20}, {0x20000, 2, 5, 9}, {0x30ff4, 3, 7, 12}}}
    };
    GFX2_VideoFrame *f = &req.cmd.upload.f;
    struct gfx2_surf **s = planes;
    struct video_plan p;
    for (u32 i = 0; i < 3; i++) {
        u32 sid, size = i ? 2 : 3;
        int rc;
        if (gfx2_surface_create(a->index, size, size, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                GFX2_USE_RENDER2D, &sid)) return 10;
        s[i] = gfx2_surf_get(sid, app.owner, &rc);
        if (!s[i]) return 10;
        f->p[i] = (GFX2_VideoRef){sid, s[i]->gen};
        kmemset(s[i]->kva, 0x5a, s[i]->bytes);
    }
    struct gfx2_surf *uv = s[2];
    allocations = 0;
    a->fence.issued = uv->last_write = 1;
    if (video_plan_input(req.a, req.ag, &req.caller, f, &p) || p.n != 3 ||
        p.plane[2].s != uv || p.plane[2].row_bytes != 2 || p.plane[2].rows != 2 ||
        p.plane[2].pitch != uv->pitch || p.plane[2].path != VIDEO_KVA) return 11;
    if (video_plan_input(req.a, req.ag + 1, &req.caller, f, &p) != OS32_ERR_STALE ||
        video_plan_input(GFX2_MAX_ADAPTERS, req.ag, &req.caller, f, &p) != OS32_ERR_INVAL) return 11;
    f->p[2].gen++;
    if (plan(&req, &p) != OS32_ERR_STALE) return 12;
    f->p[2].gen--;
    uv->owner++;
    if (plan(&req, &p) != OS32_ERR_BUSY) return 13;
    uv->owner--;
    uv->state = GFX2_ST_LOCKED_RO;
    if (video_plan_input(req.a, req.ag, &req.caller, f, &p) != OS32_ERR_BUSY) return 14;
    uv->state = GFX2_ST_LOCKED_RW;
    if (plan(&req, &p) != OS32_ERR_BUSY) return 14;
    uv->state = GFX2_ST_LOST;
    if (plan(&req, &p) != OS32_ERR_STALE) return 14;
    uv->state = GFX2_ST_IDLE;
    uv->flags = GFX2_SF_ALIAS;
    uv->role = 1;
    if (plan(&req, &p) != OS32_ERR_INVAL) return 15;
    uv->role = uv->flags = 0;
    f->p[2] = f->p[1];
    if (plan(&req, &p) != OS32_ERR_INVAL) return 15;
    f->p[2] = (GFX2_VideoRef){uv->sid, uv->gen};

    gfx2_scan_ref_get(uv);
    a->head[0].pend_sid = uv->sid;
    if (plan(&req, &p) != OS32_ERR_BUSY || a->head[0].scan_sid ||
        a->head[0].pend_sid != uv->sid || uv->scan_ref != 1) return 16;
    gfx2_scan_ref_swap(a, 0, uv);
    gfx2_scan_ref_put(uv);
    a->head[0].pend_sid = 0;
    if (plan(&req, &p) != OS32_ERR_BUSY || a->head[0].scan_sid != uv->sid ||
        uv->scan_ref != 1) return 16;
    gfx2_scan_ref_swap(a, 0, NULL);

    uv->map_as = &app;
    uv->map_npages = 1;
    uv->map_va = 0x10000;
    if (plan(&req, &p) != OS32_ERR_INVAL) return 17;
    uv->map_va = 0x31000; /* Adjacent to the final input byte. */
    u8 *kva = uv->kva;
    uv->kva = NULL;
    if (plan(&req, &p) || p.plane[2].path != VIDEO_AS_MAP || p.how != GFX2_HOW_SW) return 18;
    gfx2_map_detach(uv);
    if (plan(&req, &p) || p.how != GFX2_HOW_NOSUPPORT) return 18;
    uv->kva = kva;
    uv->flags = GFX2_SF_KEEP;
    if (plan(&req, &p) || p.how != GFX2_HOW_NOSUPPORT) return 18;
    uv->flags = 0;

    GFX2_VideoInput *in = &req.cmd.upload.in[2], saved = *in;
    in->bytes--;
    if (plan(&req, &p) != OS32_ERR_INVAL || probes) return 19;
    *in = saved;
    in->base = U32_MAX - 10;
    if (plan(&req, &p) != OS32_ERR_INVAL || probes) return 19;
    *in = saved;
    in->pitch = 1;
    if (plan(&req, &p) != OS32_ERR_INVAL || probes) return 19;
    *in = saved;
    limit--;
    if (plan(&req, &p) != OS32_ERR_INVAL || probes != 7) return 20;
    limit++;
    if (plan(&req, &p) || p.how != GFX2_HOW_SW || probes != 7) return 20;
    req.cmd.upload.check = 2;
    if (plan(&req, &p) != OS32_ERR_INVAL) return 21;
    req.cmd.upload.check = 0;
    f->fmt = GFX2_VIDEO_FMT_NV12;
    req.ag++;
    if (plan(&req, &p) != OS32_ERR_INVAL) return 21;
    *in = (GFX2_VideoInput){0};
    if (allocations || waits || a->fence.issued != 1 || uv->last_write != 1) return 22;
    for (u32 i = 0; i < 3; i++) {
        if (s[i]->dirty.w || s[i]->dirty.h) return 22;
        for (u32 j = 0; j < s[i]->bytes; j++)
            if (s[i]->kva[j] != 0x5a) return 22;
    }
    req.ag--;
    return snapshots(&req);
}

#include "gfx_config.h"
#include "pegc.h"
#include "wab_xe10.h"
#include "display_provider.h"
#include "geforce_module.h"
#include "sys/dev/video/geforce/production.h"
#include "sys/dev/pci/pci.h"

static u32 maps, collected;
static int preference, fault, no_gf, no_trident;
u32 paging_kernel_pd_phys(void) { return cr3; }
const u8 *v86_bios_real_lowmem(void)
{
    static const u8 bios[4096] = {[PEGC_BIOS_ARCH_FLAG] = PEGC_BIOS_ARCH_EXTGFX};
    return bios;
}
int pegc_identify(void) { return 1; }
int cirrus_identify(void) { return 1; }
int trident_collect(void) { collected++; return no_trident ? -1 : 0; }
int trident_map(void) { if (preference != LEDGER_SF_TRIDENT) __builtin_trap(); return 0; }
void gfx_set_backend_pref(int pref) { preference = pref; }
static int selected;
void gf_production_select(void) { selected++; }
int gf_production_selected(void) { return preference == LEDGER_SF_GEFORCE; }
#include "gf_bus.inc"
u32 recover_gf_dev(void) { return 9; }
u32 recover_gf_second(void) { return U32_MAX; }
int gf_production_identify(struct gf_production_resources *out)
{
    if (no_gf) return -1;
    *out = (struct gf_production_resources){
        .identity = {.bdf=RECOVER_GF_BDF, .device=RECOVER_GF_DEVICE},
        .bars = {{0x60000000,0x60000000,GF_PRODUCTION_BAR0_BYTES,1},
                 {0xe0000008,0xe0000000,GF_PRODUCTION_BAR1_BYTES,1},
                 {0xdf000000,0xdf000000,GF_PRODUCTION_BAR2_BYTES,1}}
    };
    return 0;
}
int paging_map_phys(u32 va, u32 pa, u32 n, u32 flags)
{
    if (va != pa || flags != (PAGE_RW | PTE_PCD)) __builtin_trap();
    maps++;
    return (fault == 1 && va == PEGC_LINEAR_ALT_BASE) || (fault == 2 && va == 0xe0000000);
}
int gfp_map(u32 phys, u32 bytes, volatile u8 **va)
{
    if (paging_map_phys(phys, phys, bytes / PAGE_SIZE, PAGE_RW | PTE_PCD)) return -1;
    *va = P2V_IO(phys);
    return 0;
}
int paging_set_not_present(u32 start, u32 end) { return 0; }
int arch_video_wc_active(void) { return 0; }
int arch_video_wc_eligible(u32 fb, u32 mapped, u32 extent, u32 regs, u32 reg_bytes) { return 1; }
int arch_video_wc_start(u32 base, u32 bytes) { return 1; }
int arch_video_wc_stop(void) { return 0; }
void serial_puts_polled(const char *s) {}
static int identified(void) { return 1; }
static void bound(void) {}

static int boot_case(int pref, int fail)
{
    preference = pref;
    fault = fail;
    maps = collected = 0;
    initialized = 0;
    arena_top = 0;
    kmemset(ledger_resources, 0, sizeof(ledger_resources));
    kmemset(ledger_surfaces, 0, sizeof(ledger_surfaces));
    host_pool_boot(fail == 3 ? MEM_PHYS_EXEC_FLOOR / 1024 + 160 : 8192);
    ledger_regions[ledger_region_count++] = (struct ledger_region){.first=0xa0, .end=0xf0,
        .type=LEDGER_R_FIXED, .owner=LEDGER_OWNER_KERNEL, .cache=LEDGER_CACHE_UC};
    display_provider_boot_reserve(pref, bound);
    if (ledger_regions[1].owner != LEDGER_OWNER_GFX ||
        ledger_regions[1].res_mask != 3 || maps < 3 || collected != 1 || ledger_resources[0].decode_first != PEGC_LINEAR_BASE/PAGE_SIZE ||
        ledger_resources[1].decode_first != WAB_XE10_WIN_BASE/PAGE_SIZE ||
        ledger_resources[1].map_end || ledger_resources[2].map_end - ledger_resources[2].map_first != 512 ||
        ledger_resources[3].decode_first != PEGC_LINEAR_ALT_BASE/PAGE_SIZE ||
        !!ledger_resources[3].map_end != (fail != 1) || !ledger_resources[0].map_end ||
        (!no_gf && ledger_resources[6].bdf != RECOVER_GF_BDF)) return 30;
    for (u32 role = 0; role < 2; ++role) {
        u32 r = role ? LEDGER_ROLE_CLIENT : LEDGER_ROLE_DISPLAY;
        if (!!ledger_surface_find(LEDGER_SF_PEGC, r) != (pref == GFX_PREF_AUTO && !fail) ||
            !!ledger_surface_find(LEDGER_SF_CIRRUS, r) != (pref == GFX_PREF_AUTO) ||
            !ledger_surface_find(LEDGER_SF_PC98, r)) return 31;
    }
    if (pref != LEDGER_SF_GEFORCE) return maps == 3 && !ledger_resources[4].map_end ? 0 : 30;
    u32 who, rid;
    if (fail == 2)
        return ledger_resources[4].map_end && !ledger_resources[5].map_end &&
               geforce_resource_lookup(0x60000000, 1, &who, &rid) ? 0 : 32;
    if (fail == 3)
        return ledger_surface_find(LEDGER_SF_GEFORCE, LEDGER_ROLE_DISPLAY) ||
               ledger_surface_find(LEDGER_SF_GEFORCE, LEDGER_ROLE_CLIENT) ? 31 : 0;
    if (geforce_resource_lookup(0xefffffff, 1, &who, &rid) || who == LEDGER_OWNER_GFX ||
        rid != 5 || !geforce_resource_lookup(0xefffffff, 2, &who, &rid)) return 32;
    struct geforce_platform *p = geforce_platform_get();
    if (p->diag_held() || p->diag_use(true) || !p->diag_held() || devres_current() != who ||
        p->diag_use(true) != OS32_ERR_BUSY || p->diag_use(false) || devres_current()) return 32;
    p->identify = identified;
    struct ledger_region *region = 0;
    for (u32 i = 0; i < ledger_region_count; i++)
        if (ledger_regions[i].res_mask & (1U << rid)) region = &ledger_regions[i];
    if (!region || region->owner != who) return 32;
    if (!(region->res_mask & (1U << 6))) return 33;
    static struct gf_production prod;
    for (u32 i = 0; i < RECOVER_BAR_COUNT; ++i) prod.display.bars[i] = p->resources->bars[i];
    if (gf_production_mapped(&prod)) return 33;
    struct ledger_resource *other = &ledger_resources[7];
    struct ledger_resource raw = {.bus=LEDGER_BUS_PCI, .width_basis=LEDGER_WB_RAW,
        .decode_first=0xe0001, .decode_end=0xe0001};
    u32 raw_id;
    if (!ledger_resource_add(&raw, &raw_id) || raw_id != 7) return 33;
    if (!geforce_wc_start()) return 33;
    other->decode_end++;
    if (geforce_wc_start()) return 33;
    other->decode_first = other->decode_end;
    ledger_resources[rid].decode_end = region->first + 1;
    if (geforce_wc_start()) return 33;
    return 0;
}

/* auto: GeForce、Trident の順で在る方に決まり、固定窓の装置の面は作らない。 */
static int auto_case(int gf, int expect)
{
    no_gf = !gf;
    no_trident = 0;
    preference = GFX_PREF_AUTO;
    selected = 0;
    fault = 0;
    maps = collected = 0;
    initialized = 0;
    arena_top = 0;
    kmemset(ledger_resources, 0, sizeof(ledger_resources));
    kmemset(ledger_surfaces, 0, sizeof(ledger_surfaces));
    host_pool_boot(8192);
    ledger_regions[ledger_region_count++] = (struct ledger_region){.first=0xa0, .end=0xf0,
        .type=LEDGER_R_FIXED, .owner=LEDGER_OWNER_KERNEL, .cache=LEDGER_CACHE_UC};
    display_provider_boot_reserve(GFX_PREF_AUTO, bound);
    return preference == expect && selected == gf && ledger_surface_find(LEDGER_SF_PC98, LEDGER_ROLE_CLIENT) &&
           !ledger_surface_find(LEDGER_SF_PEGC, LEDGER_ROLE_CLIENT) &&
           !ledger_surface_find(LEDGER_SF_CIRRUS, LEDGER_ROLE_CLIENT) ? 0 : 31;
}

static int test_all(void)
{
    int rc = cases();
    if (rc) return rc;
    if (host_call(93, fd, 3*1024*1024) || map_pages(MEM_PHYS_EXEC_FLOOR, 3*1024*1024, 0)) return 30;
#ifdef GF_BOOT_TEST
    if ((rc = boot_case(LEDGER_SF_GEFORCE, 2))) return rc;
    if ((rc = boot_case(LEDGER_SF_GEFORCE, 3))) return rc;
    return boot_case(LEDGER_SF_GEFORCE, 0);
#else
    if ((rc = boot_case(LEDGER_SF_PC98, 0))) return rc;
    if ((rc = auto_case(1, LEDGER_SF_GEFORCE)) || (rc = auto_case(0, LEDGER_SF_TRIDENT))) return rc;
    no_gf = no_trident = 1;
    if ((rc = boot_case(GFX_PREF_AUTO, 1)) || (rc = boot_case(GFX_PREF_AUTO, 3))) return rc;
    return boot_case(GFX_PREF_AUTO, 0);
#endif
}

void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(test_all()));
    __builtin_unreachable();
}
