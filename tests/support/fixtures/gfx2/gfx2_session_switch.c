/* Hardware, memory budget and console endpoints for the real display entry points. */
#include "sys/hal/gfx/gfx_core.c"
struct kdebug kdebug;
u8 kdebug_post_probe_armed;
#include "sys/kern/mm/pgalloc.h"
#include "sys/fs/fd_redirect.h"
#include "tests/support/fixtures/fm_control/check.h"

__attribute__((weak)) void gfx2_windows_to_ram(struct gfx2_adapter *a) { (void)a; }

#if CASE >= 35
#include "gfx_dirty.h"
#include "pc98.h"
#include "sys/platform/pc98/video/pc98_video.h"
#include "sys/platform/pc98/video/splash_raster.h"
#endif

#ifdef GF_HANDOFF
/* Packed fixture allocations are monotonic across the whole round trip. */
enum { FRAME_BYTES = 640 * 480, HEAP_BYTES = 320 * 1024 };
#else
enum { FRAME_BYTES = 640 * 480, HEAP_BYTES = 192 * 1024 };
#endif
static u8 draw[FRAME_BYTES] __attribute__((aligned(PAGE_SIZE)));
#ifdef GF_HANDOFF
static u8 scan[FRAME_BYTES * 8];
static u8 scratch[FRAME_BYTES * (HANDOFF_CASE == 16 ? 32 : 16) + PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
#else
static u8 scan[FRAME_BYTES];
static u8 scratch[FRAME_BYTES * 2 + 2 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
#endif
static u8 dirty_storage[4][32 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static unsigned dirty_live, dirty_frees, dirty_count[4], taking_dirty;

int __real_gfx2_dirty_alloc(struct gfx2_binding *, const GFX2_ModeInfo *);
int __wrap_gfx2_dirty_alloc(struct gfx2_binding *b, const GFX2_ModeInfo *m)
{
    taking_dirty = 1;
    int rc = __real_gfx2_dirty_alloc(b, m);
    taking_dirty = 0;
    return rc;
}
static unsigned heap_used, page_used, capacity = sizeof(scratch) / PAGE_SIZE;
static unsigned owner = APP_ID_SHELL, stop_calls, faults;
static int gui = 1, cui, bound, restore_calls, bind_fail, stop_fail, grant_fail, present_fail;
static int rebind_fail;
static unsigned enters, switch_hooks, selections, probes, restores, inits, key_queries;
static const char *claim_error;
static unsigned present_owner_at_transfer, presents;
static struct addrspace as;
static PaletteEntry palette[256];
static struct gfx_provider provider;
static GfxMode mode = {.width=640, .height=480, .pitch=640, .format=GFX_FMT_PACKED8};
unsigned input_test_irq;
u32 gfx_surface_unready;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];

#if CASE >= 35
static u8 banks[2][GFX_BB_PLANES][GFX_PLANE_SZ];
static u16 chars[TVRAM_COLS * TVRAM_ROWS], attrs[TVRAM_COLS * TVRAM_ROWS];
static int access_page;
static unsigned phase;
#if CASE == 36
static unsigned port_writes, palette_defaults, palette_applied, regen_checks;
static int mode_rejected, check_palette_order;
#endif

static void port(unsigned reg, unsigned value)
{
#if CASE == 36
    ++port_writes;
#endif
    if (reg == GDC_ACCESS_PAGE) access_page = value == GDC_PAGE_1;
}

static void *vram_plane(u32 address)
{
    static const u32 planes[] = {VRAM_PLANE_B, VRAM_PLANE_R, VRAM_PLANE_G, VRAM_PLANE_I};
    for (unsigned i = 0; i < GFX_BB_PLANES; ++i)
        if (address == planes[i]) return banks[access_page][i];
    __builtin_trap();
}

#pragma push_macro("P2V")
#pragma push_macro("P2V_IO")
#undef P2V
#undef P2V_IO
#undef _out
#undef _in
#define P2V(address) vram_plane(address)
#define P2V_IO(address) ((address) == TVRAM_CHAR_BASE ? chars : attrs)
#define _out(reg, value) port(reg, value)
#define _in(reg) ((++phase & 1) ? GDC_STAT_VSYNC : 0)
#include "sys/platform/pc98/gfx_init.c"
#include "sys/platform/pc98/gfx_scroll.c"
#include "sys/platform/pc98/video/gfx_vram.c"
#pragma pop_macro("P2V_IO")
#pragma pop_macro("P2V")

void palette_init(void)
{
#if CASE == 36
    ++palette_defaults;
    kmemset(palette, 0, sizeof(palette));
#endif
}
struct SplashRaster *pc98_splash_raster_state(void) { __builtin_trap(); }
int pc98_splash_raster_table(struct SplashRaster *state, const GFX_RasterPalTable *table)
{ __builtin_trap(); }
#else
void display_flip_pages(int display, int access) { __builtin_trap(); }
#endif

static int fixture_defaults(void)
{
    kmemset(scan, 0, mode.pitch * mode.height);
    kmemset(draw, 0, mode.pitch * mode.height);
    return 0;
}

static void initialize(void)
{
    ++inits;
    bound = 1;
    kmemset(scan, 0, mode.pitch * mode.height);
    kmemset(draw, 0, mode.pitch * mode.height);
    dirty_queue.count = prev_dirty.count = 0;
}

static int present(int x, int y, int w, int h)
{
    if (!bound || present_fail) return OS32_ERR_IO;
    present_owner_at_transfer = appslot_gfx_owner();
    presents++;
    for (int row = y; row < y + h; ++row)
        kmemcpy(scan + row * mode.pitch + x, draw + row * mode.pitch + x, w);
    KDEBUG_ACCOUNT(gfx_counters.commits++);
    return 0;
}

static void set_palette(int first, int count, const u8 *rgb)
{
    for (int i = 0; i < count; ++i)
        palette[first + i] = (PaletteEntry){rgb[3*i], rgb[3*i+1], rgb[3*i+2]};
}

#if CASE >= 36
static int apply_legacy_palette(void *ctx, u32 first, u32 count, const u32 *rgb)
{
    u8 rgb444[16 * 3];
#if CASE == 36
    check(first == 0 && count == 16 && rgb[2] == 0xbb2277 &&
          palette_defaults == 2 && !palette[2].r && !regen_checks,
          "restore RGB444 after start and before regeneration");
#endif
    for (u32 i = 0; i < count; ++i) {
        rgb444[3*i] = (rgb[i] >> 16 & 255) / 17;
        rgb444[3*i+1] = (rgb[i] >> 8 & 255) / 17;
        rgb444[3*i+2] = (rgb[i] & 255) / 17;
    }
    set_palette(first, count, rgb444);
#if CASE == 36
    ++palette_applied;
#endif
    return 0;
}
#endif

#ifdef GFX2_PACKED_CORE
static int switch_active;
static void shutdown(void)
{
    bound = cui = 0;
    if (switch_active) {
        gfx2_adapters[0].flags &= ~GFX2_AF_ACTIVE;
        gfx2_adapters[1].flags |= GFX2_AF_ACTIVE;
    }
}
#else
static void shutdown(void)
{
    if (CASE == 2 || CASE == 34 || CASE >= 37) {
        check(devres_current() && stop_calls == ++switch_hooks + (CASE == 39 && stop_calls == 3), "stop before shutdown before release");
    }
    bound = 0;
    cui = 0;
}
#endif
static void enter(void) { enters++; }
#if OF_FIXTURE
#include "sys/dev/video/of_fb/backend_of_fb.h"
GfxBackend gfx_backend_of_fb =
#else
GfxBackend gfx_backend_pc98 =
#endif
    {.name="fixture", .mode_count=1, .modes=&mode,
#if OF_FIXTURE
    .leave=of_fb_leave_palette, .probe=of_fb_ready,
#endif
    .child_defaults=fixture_defaults, .init=initialize, .shutdown=shutdown, .enter=enter, .present_rect=present, .set_palette=set_palette};
static int stop(void *ctx)
{
    stop_calls++;
#ifdef GFX2_PACKED_CORE
    extern int stop_results[8];
    return stop_calls <= 8 ? stop_results[stop_calls - 1] : 0;
#else
    return stop_fail ? OS32_ERR_IO : 0;
#endif
}
const GfxBackendV2 gfx2_v1_shim = {0};
const GfxBackendV2 gfx2_lost_be = {0};
static int enum_head(void *ctx, u32 head, GFX2_HeadInfo *out)
{
    return gfx2_v1_enum_head(provider.v1, CASE == 9 ? 0 : head, out);
}
#if CASE >= 36
static int enum_conn(void *ctx, u32 conn, GFX2_ConnectorInfo *out)
{
    return gfx2_v1_enum_conn(provider.v1, conn, out);
}
#endif
static int dpms(void *ctx, u32 head, u32 state) { return 0; }
static int enum_mode(void *ctx, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    return gfx2_v1_enum_mode(provider.v1, CASE == 9 ? 0 : head, fmt, index, out);
}
#ifdef GFX2_PACKED_CORE
static GfxBackendV2 v2 = {.stop=stop, .dpms=dpms, .enum_head=enum_head, .enum_mode=enum_mode,
#else
static const GfxBackendV2 v2 = {.stop=stop, .dpms=dpms, .enum_head=enum_head, .enum_mode=enum_mode,
#endif
#if CASE >= 36
    .palette=apply_legacy_palette, .enum_conn=enum_conn,
#endif
};

const struct gfx_provider *display_provider_for(const GfxBackend *be) { return &provider; }
#if OF_FIXTURE
int display_provider_builtin_pref(void) { return 0; }
#endif
/* Packed DRAW fixtures reuse CASE 2 with a single backend. */
#ifdef GFX2_PACKED_CORE
enum { switch_devices = 0 };
#else
enum { switch_devices = CASE == 2 };
#endif
static GfxBackend alternate;
static int selected_pref, prefer_alternate;
int display_provider_preference(void) { return prefer_alternate || CASE == 2 || CASE == 5 || CASE == 6 ? 5 : 0; }
u32 display_provider_key(const GfxBackend *be)
{
    ++key_queries;
    if (switch_devices)
        return be == DISPLAY_FALLBACK_BACKEND ? LEDGER_MAX_OWNERS : LEDGER_OWNER_GFX;
    return CASE >= 35 || (CASE == 2 && selected_pref == 1) ? LEDGER_MAX_OWNERS : LEDGER_OWNER_GFX;
}
int display_provider_probe(GfxBackend *be) { ++probes; return 1; }
int display_provider_initialized(GfxBackend *be) { return !be->probe || be->probe(); }
void display_provider_cancel(GfxBackend *be) {}
int display_provider_select(int pref, int legacy, GfxBackend *only, display_try_fn select)
{
#ifndef GFX2_PACKED_CORE
    if ((CASE == 2 || CASE == 34 || CASE >= 37) && stop_calls)
        check(switch_hooks + (CASE == 39 && stop_calls == 3) == stop_calls && !devres_current(), "release before next acquisition");
#endif
    ++selections;
    if (only) ++restores;
    selected_pref = pref;
    if (only) return select(only, legacy);
    return select((switch_devices || CASE == 5 || CASE == 6 || CASE == 30) && pref == 5 ? &alternate :
                  (CASE == 30 ? DISPLAY_FALLBACK_BACKEND : provider.v1), legacy);
}
GfxBackend *display_provider_fallback(void) { return DISPLAY_FALLBACK_BACKEND; }
u32 display_provider_ledger(const GfxBackend *be) { return provider.kind; }
int display_provider_client_before_init(const GfxBackend *be)
{
#ifdef GF_HANDOFF
    return 1;
#else
    return 0;
#endif
}
int display_provider_idle_safe(int pref) { return CASE >= 35; }
#if !OF_FIXTURE
void display_provider_raster_reset(void) {}
#endif
#if OF_FIXTURE
int display_provider_v1_width(void) { return mode.width; }
#endif
int display_provider_init_failed(GfxBackend *be) { return 1; }
int display_provider_restore_fallback(GfxBackend *be) { return 0; }
int display_provider_font_ready(void) { return 1; }
int display_provider_register_selected(const struct gfx_provider *p)
{
    if (CASE == 30) gfx2_adapters[0].v1 = provider.v1 = g_backend;
    if (CASE == 5 || CASE == 6) {
        int child = g_backend == DISPLAY_FALLBACK_BACKEND;
        int second = CASE == 6 ? !child : child;
        gfx2_adapters[0].flags = second ? 0 : GFX2_AF_ACTIVE;
        gfx2_adapters[1].flags = second ? GFX2_AF_ACTIVE : 0;
        if (bind_fail) check(child, "failed bind on builtin adapter");
    }
    if (bind_fail) { bind_fail--; return OS32_ERR_IO; }
    gfx2_adapters[0].gen++;
    return v1_bridge_rebind();
}
struct ledger_surface *ledger_surface_find(u32 backend, u32 role)
{
    for (u32 i = 0; i < 2; i++)
        if (ledger_surfaces[i].backend == backend && ledger_surfaces[i].role == role)
            return &ledger_surfaces[i];
    return NULL;
}
int ledger_surface_regen(u32 sid, const struct ledger_surface *s)
{
#if CASE == 36
    if (check_palette_order) {
        check(palette_applied == 1 && palette[2].r == 11 && palette[2].g == 2 &&
              palette[2].b == 7, "restore RGB444 before regeneration");
        ++regen_checks;
    }
#endif
    if (rebind_fail)
        for (u32 i = 0; i < GFX2_MAX_SURFACES; i++)
            if (gfx2_surfs[i].role == GFX2_ROLE_DISPLAY)
                gfx2_surfs[i].flags |= GFX2_SF_KEEP;
    return 1;
}
int lease_cancel_surface(u32 sid) { ledger_surfaces[sid].lease_count = 0; return 0; }
u32 paging_current_cr3(void) { return 0; }
u32 paging_kernel_pd_phys(void) { return 0; }
void paging_load_cr3(u32 p) {}
void fd_redirect_save(FdRedirectState *state) {}
void fd_redirect_restore(FdRedirectState *state) {}
void fd_redirect_clear_state(FdRedirectState *state) {}
void palette_shadow_reset(void) { kmemset(palette, 0, sizeof(palette)); }
const PaletteEntry *palette_get_all(void) { return palette; }
void palette_set(int idx, u8 r, u8 g, u8 b) { }
void palette_shadow_set(int idx, u8 r, u8 g, u8 b) { palette[idx] = (PaletteEntry){r, g, b}; }
void gfx_policy_reeval(void) {}
int con_sink_is_enabled(void) { return gui; }
int res_owner_get(void) { return owner; }
void res_owner_set(int id) { owner = id; }
#if CASE == 10
#include "sys/input/input_context.h"
volatile u32 kctx_irq_depth, kctx_exc_depth;
#else
int input_display_restore_lock(unsigned *flags) { *flags = 0; return 0; }
#endif
#ifdef GFX2_PACKED_CORE
volatile int ring3_in_syscall, ring3_wm_depth;
int ring3_call_from_user(void) { return ring3_in_syscall && !ring3_wm_depth; }
#else
int ring3_call_from_user(void) { return owner != APP_ID_SHELL; }
#endif
int caller_access_get_user(struct caller_access *c) { c->app_id = owner; return 1; }
void shell_print(const char *s, u8 attr) { claim_error = s; }
void kapi_sys_exit(int status) { check(0, "unexpected exit"); }
void gui_display_failed(void) { faults++; }
/* Layer storage is independent of the snapshot and DRAW budgets under test. */
#ifdef OBSERVE_PARENT
static unsigned unparks;
int __real_gfx2_layer_unpark(struct gfx2_adapter *);
int __wrap_gfx2_layer_unpark(struct gfx2_adapter *a)
{
    ++unparks;
    return __real_gfx2_layer_unpark(a);
}
#endif
static int taking_layer, refuse_base;
static int fail_layer = -1;
static u8 layer_heap[8][HEAP_BYTES] __attribute__((aligned(16)));
static u8 bases[4][FRAME_BYTES * 4] __attribute__((aligned(PAGE_SIZE)));
static unsigned layer_used[8], base_used[4], layer_live, base_live;
#ifdef WATCH_LAYER_ALLOC
static unsigned allocation_attempts;
#endif
int __real_layer_head_new(struct gfx2_adapter *, u32, struct gfx2_binding *);
int __wrap_layer_head_new(struct gfx2_adapter *a, u32 head, struct gfx2_binding *b)
{
    if ((int)head == fail_layer) {
        fail_layer = -1;
        return OS32_ERR_NOSPC;
    }
    taking_layer = 1;
    int rc = __real_layer_head_new(a, head, b);
    taking_layer = 0;
    return rc;
}

void *kmalloc(u32 bytes)
{
#ifdef WATCH_LAYER_ALLOC
    ++allocation_attempts;
#endif
    if (taking_layer) {
        if (refuse_base && bytes == 16384) return NULL;
        for (unsigned i = 0; i < 8; ++i) if (!layer_used[i] && bytes <= sizeof(layer_heap[i])) {
            layer_used[i] = bytes;
            ++layer_live;
            return layer_heap[i];
        }
        return NULL;
    }
#if CASE >= 35
    return NULL;
#else
    if (bytes > HEAP_BYTES - heap_used) return NULL;
    heap_used += bytes;
    static u8 heap[HEAP_BYTES];
    return heap + heap_used - bytes;
#endif
}
void *kzalloc(u32 bytes)
{
    void *p = kmalloc(bytes);
    if (p) kmemset(p, 0, bytes);
    return p;
}
void kfree(void *p)
{
    for (unsigned i = 0; i < 8; ++i) if (p == layer_heap[i]) {
        check(layer_used[i] != 0, "layer heap returned once");
        layer_used[i] = 0;
        --layer_live;
        return;
    }
#if CASE >= 35
    check(!p, "unexpected heap return");
#else
#ifdef GFX2_PACKED_CORE
    extern unsigned packed_frees;
    if (p) packed_frees++;
#else
    heap_used = 0;
#endif
#endif
}
u32 pgalloc_limit_pfn(void) { return ~0u; }
int pgalloc_alloc_n_owner(u32 who, int n, u32 first, u32 end, u32 flags, u32 *pfn)
{
#ifdef WATCH_LAYER_ALLOC
    ++allocation_attempts;
#endif
    if (taking_dirty) {
        check(who == LEDGER_OWNER_KERNEL, "dirty owner");
        for (unsigned i = 0; i < 4; ++i) {
            if (dirty_count[i] || n <= 0 || (unsigned)n > sizeof(dirty_storage[i])/PAGE_SIZE) continue;
            dirty_live |= 1u << i;
            dirty_count[i] = n;
            *pfn = V2P(dirty_storage[i])/PAGE_SIZE;
            return 1;
        }
        return 0;
    }
    if (taking_layer) {
        check(who == LEDGER_OWNER_KERNEL, "base owner");
        for (unsigned i = 0; i < 4; ++i) if (!base_used[i] && !refuse_base &&
            n > 0 && (unsigned)n <= sizeof(bases[i])/PAGE_SIZE) {
            base_used[i] = n;
            ++base_live;
            kmemset(bases[i], 0xa5, n * PAGE_SIZE);
            *pfn = V2P(bases[i]) / PAGE_SIZE;
            return 1;
        }
        return 0;
    }
#ifdef GFX2_PACKED_CORE
    if ((who != LEDGER_OWNER_KERNEL && who != owner) || page_used || (unsigned)n > capacity) return 0;
#else
    if (who != LEDGER_OWNER_KERNEL || page_used || (unsigned)n > capacity) return 0;
#endif
    page_used += n;
    *pfn = V2P(scratch) / PAGE_SIZE;
    return 1;
}
int pgalloc_free_n_owner(u32 who, u32 pfn, int n)
{
    for (unsigned i = 0; i < 4; ++i) if (P2V(pfn * PAGE_SIZE) == dirty_storage[i]) {
        check(who == LEDGER_OWNER_KERNEL && dirty_count[i] == (unsigned)n, "dirty returned once");
        dirty_count[i] = 0;
        dirty_live &= ~(1u << i);
        ++dirty_frees;
#ifdef GFX2_PACKED_CORE
        extern unsigned packed_frees;
        ++packed_frees;
#endif
        return 1;
    }
    for (unsigned i = 0; i < 4; ++i) if (P2V(pfn * PAGE_SIZE) == bases[i]) {
        check(who == LEDGER_OWNER_KERNEL && base_used[i] == (unsigned)n, "base returned once");
        base_used[i] = 0;
        --base_live;
        return 1;
    }
#ifdef GFX2_PACKED_CORE
    check((who == LEDGER_OWNER_KERNEL || who == owner) && P2V(pfn * PAGE_SIZE) == scratch &&
#else
    check(who == LEDGER_OWNER_KERNEL && P2V(pfn * PAGE_SIZE) == scratch &&
#endif
          (unsigned)n == page_used, "wrong snapshot allocation returned");
    page_used = 0;
    return 1;
}
#if defined(GFX2_PACKED_CORE) || CASE == 5 || CASE == 6
struct gfx2_adapter *gfx2_active(void) { return gfx2_adapters[0].flags & GFX2_AF_ACTIVE ? gfx2_adapters : &gfx2_adapters[1]; }
#else
struct gfx2_adapter *gfx2_active(void) { return gfx2_adapters; }
#endif
struct gfx2_adapter *gfx2_adapter_get(u32 i) { return i < (CASE == 6 ? 2 : 1) ? &gfx2_adapters[i] : NULL; }
#ifndef GF_DISPLAY_FENCE
#ifdef GFX2_PACKED_CORE
void gfx2_adapter_lost(struct gfx2_adapter *a, int held)
{
    if (a->state == GFX2_AD_OK) {
        a->gen++;
        a->state = held || a->be->stop(a->ctx) ? GFX2_AD_LOST_HELD : GFX2_AD_LOST;
    } else if (held) {
        a->state = GFX2_AD_LOST_HELD;
    }
}
#else
void gfx2_adapter_lost(struct gfx2_adapter *a, int held) { a->state = held ? GFX2_AD_LOST_HELD : GFX2_AD_LOST; }
#endif
int gfx2_surf_quiesce(struct gfx2_surf *surf, u32 dl) { return 0; }
void gfx2_adapter_recovered(struct gfx2_adapter *a) { a->state = GFX2_AD_OK; }
#endif
int gfx_fullscreen_owner(void) { return appslot_gfx_owner() != APP_ID_SHELL; }
void gfx_policy_scan_changed(void) {}
#ifdef GFX2_PACKED_CORE
void gfx2_detach_stopped_heads(struct gfx2_adapter *a)
{
    if (a->provider && a->provider->stop_before_detach && a->be->stop(a->ctx) < 0) {
        gfx2_adapter_lost(a, 1);
        return;
    }
    if (a->state != GFX2_AD_LOST_HELD)
        for (u32 h = 0; h < a->heads; h++) gfx2_head_detach(a, h);
}
#else
void gfx2_detach_stopped_heads(struct gfx2_adapter *a) { gfx2_head_detach(a, 0); }
#endif
#if CASE < 35
void gfx_planar_present_dirty(int sync) {}
void gfx_planar_present_raster(GFX_RasterPalTable *table) {}
#endif
int gfx2_sync_get(const struct gfx2_adapter *a, u32 head, GfxSyncCtx **ctx, u32 *m)
#ifdef GFX2_PACKED_CORE
{ extern int direct; if (!direct) return OS32_ERR_NOTFOUND; *ctx=(GfxSyncCtx *)&as; *m=direct == 2 ? GFXSYNC_SHADOW : GFXSYNC_DIRECT; return 0; }
#else
{ return OS32_ERR_NOTFOUND; }
#endif
#ifndef GF_DISPLAY_FENCE
int gfx2_cpu_begin(struct gfx2_surf *s, u32 access, u32 deadline) { return 0; }
void gfx2_cpu_end(struct gfx2_surf *s, u32 access, const struct gfx2_rect *r) {}
int gfx2_fence_done(struct gfx2_adapter *a, u32 fence) { return 1; }
void gfx2_fence_drain_stopped(struct gfx2_adapter *a) { __builtin_trap(); }
#endif
/* No VRAM heap in these providers. A backing allocation would be a regression. */
#ifndef GF_DISPLAY_FENCE
int gfx2_heap_alloc(struct gfx2_heap *h, u32 bytes, u32 align, u32 *off) { __builtin_trap(); }
int gfx2_gart_alloc(struct gfx2_adapter *a, struct gfx2_surf *s, u32 who) { __builtin_trap(); }
int gfx2_sysmem_alloc(struct gfx2_surf *s, u32 who) { __builtin_trap(); }
#ifdef GFX2_PACKED_CORE
u32 gfx2_quar_owner;
int gfx2_gart_quarantine(struct gfx2_surf *s) { __builtin_trap(); }
#else
#include "gfx2_sw.h"
int gfx2_heap_free(struct gfx2_heap *h, u32 off) { __builtin_trap(); }
int gfx2_gart_free(struct gfx2_adapter *a, struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_sysmem_free(struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_surf_quarantine(struct gfx2_surf *s) { __builtin_trap(); }
void gfx2_prop_owner_exit(u32 owner) { __builtin_trap(); }
void gfx2_quarantine_drain(struct gfx2_adapter *a) { __builtin_trap(); }
int gfx2_check_exec(struct gfx2_adapter *a, const struct gfx2_exec *e, u32 *how) { __builtin_trap(); }
int gfx2_emit_hw(struct gfx2_adapter *a, const struct gfx2_exec *e, bool batch) { __builtin_trap(); }
int gfx2_fence_wait_k(struct gfx2_adapter *a, u32 f, u32 dl) { __builtin_trap(); }
int gfx2_fence_query(u32 adapter, u32 *completed, u32 *failed) { return 0; }
void gfx2_fence_commit_fail(struct gfx2_adapter *a, u32 f, struct gfx2_surf *d,
                            struct gfx2_surf *s, int rc) { __builtin_trap(); }
#endif
#endif
#ifndef GFX2_PACKED_CORE
/* An idle DRAW has no mapping or staging transfer. */
u32 paging_pte_flags(u32 va) { __builtin_trap(); }
int paging_gfx2_map(struct addrspace *as, u32 va, u32 pa, u32 n, u32 flags)
{ __builtin_trap(); }
int gfx2_gart_pfns(const struct gfx2_surf *s, const u32 **pfns, u32 *n)
{ __builtin_trap(); }
int gfxsync_read_rows(GfxSyncCtx *ctx, u32 x, u32 y, u32 w, u32 h, u8 *dst, u32 pitch)
{ __builtin_trap(); }
int gfxsync_write_rows(GfxSyncCtx *ctx, u32 x, u32 y, u32 w, u32 h, const u8 *src, u32 pitch)
{ __builtin_trap(); }
#endif
#ifdef GFX2_PACKED_CORE
static int unmap_rc;
int paging_lease_unmap(struct addrspace *mapped, u32 base, u32 pages) { return unmap_rc; }
#else
int paging_lease_unmap(struct addrspace *mapped, u32 base, u32 pages) { return 0; }
#endif
int gfx2_caller_get(struct gfx2_caller *c)
{
    *c = (struct gfx2_caller){.app_id=owner,.owner=owner,.as=&as};
    return 0;
}

#if OF_FIXTURE
void pm_rh_text_open(u32 fb_va) {}
void pm_rh_text_putc(char ch) {}
int bootlog_is_active(void) { return 0; }
#include "sys/platform/powermac/console_text.c"
void pointer_set_bounds(i16 x_min, i16 y_min, i16 x_max, i16 y_max)
{
    (void)x_min; (void)y_min; (void)x_max; (void)y_max;
}

void of_fb_leave_palette(void) {}
int of_fb_ready(void)
{
    if (CASE == 8 && grant_fail) { grant_fail = 0; return 0; }
    /* Case 24 fails only the grant, after the probes of a restart have passed. */
    if (CASE == 24 && grant_fail) return !gfx_started;
    return bound && !grant_fail;
}
int of_fb_restore_palette(int first, int count, const u8 *rgb)
{
    set_palette(first, count, rgb);
    return 0;
}
int of_fb_palette(int first, int count, const u8 *rgb)
{
    if (!display_provider_present_ok()) return OS32_ERR_BUSY;
    return of_fb_restore_palette(first, count, rgb);
}
int pm_console_text_ready(void) { return cui; }
void pm_console_text_state(int present, int mapped, int font, u32 gen)
{
    cui = present && mapped && font;
}
int gfx_console_open(u32 index, u32 head, struct gfx_console_target *out)
{
    *out = (struct gfx_console_target){.sid=1,.head=head,.generation=1};
    gfx2_adapters[0].head[0].scan_sid = 1;
    return 0;
}
int gfx_console_close(struct gfx_console_target *out) { return 0; }
int pm_console_retarget(struct gfx_console_target *target)
{
    check(!devres_current() && palette[255].r == 255 && !palette[0].r, "console colors before retarget");
    restore_calls++;
    return 0;
}
void pm_console_detach(void) {}
void kcg_file_unload(void) {}
void kprintf(u8 attr, const char *format, ...) {}
const struct pm_rh_colors *pm_rh_full_colors(void)
{
    static const u8 clut[256][3] = {[255]={255,255,255}};
    static const struct pm_rh_colors colors = {.clut=clut};
    return &colors;
}
#include GFX2_PROVIDER_BODY
#endif

#if CASE < 35 && !defined(GFX2_PACKED_CORE)
static u8 parent_draw[FRAME_BYTES], second_draw[FRAME_BYTES];
static unsigned returned[2];

static int bind_parent(void *ctx, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    if (bind_fail) { bind_fail--; return OS32_ERR_IO; }
    u8 *pixels = head ? second_draw : parent_draw;
    *out = (struct native_screen){.display_fmt=m->fmt, .transfer_fmt=m->fmt, .ctx=pixels,
        .draw={.w=m->w, .h=m->h, .fmt=m->fmt, .pitch=m->w, .bytes=m->w*m->h,
               .pool=GFX2_POOL_SYSMEM, .kva=pixels}};
    kmemset(pixels, 0, sizeof(pixels));
    return 0;
}

static int parent_rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    check(!r->x && !r->y && pitch == mode.pitch && r->w == pitch && r->h == mode.height,
          "complete parent DRAW");
    if (write) kmemcpy(ctx, p, pitch * r->h);
    else kmemcpy(p, ctx, pitch * r->h);
    return 0;
}

static int parent_present(void *ctx, const struct gfx2_rect *r)
{
    if (present_fail) return OS32_ERR_IO;
    present_owner_at_transfer = appslot_gfx_owner();
    presents++;
    kmemcpy(scan, ctx, mode.pitch * mode.height);
    return 0;
}

static int parent_colors_apply(void *ctx, u32 first, u32 count, const u32 *colors) { return 0; }
static void parent_release(void *ctx) { ++returned[ctx == second_draw]; }
static const struct native_ops parent_ops = {
    .native_mode=enum_mode, .bind_screen=bind_parent, .rows=parent_rows, .present=parent_present
};
#endif

#if CASE >= 35
static unsigned reads, binds, starts, releases;
static u8 screen_contexts[2];

static void release_screen(void *ctx)
{
    check(releases < 2 && ctx == &screen_contexts[releases], "correct context returned once");
    ++releases;
}

static int native_mode(void *ctx, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    if (head || fmt || index > 1) return OS32_ERR_INVAL;
    *out = (GFX2_ModeInfo){.id=index + 1, .w=GFX_WIDTH,
                          .h=index ? GFX_HEIGHT_200 : GFX_HEIGHT, .fmt=GFX_FMT_PLANAR4};
    return 0;
}

static int bind_screen(void *ctx, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    *out = (struct native_screen){.transfer_fmt=GFX2_FMT_INDEX8,
        .draw={.w=m->w, .h=m->h, .fmt=m->fmt, .pool=GFX2_POOL_SYSMEM}};
#if CASE == 36
    if (m->id == 2) {
        if (mode_rejected) return OS32_ERR_NOSPC;
        check(gfx_select_mode(provider.v1, 1), "select 200-line device mode");
        gfx_current_height = m->h;
        gfx_reset_page_history();
        pc98_start_selected_mode(1, bb, GFX_BPL * m->h);
        check_palette_order = 1;
    }
#endif
    out->ctx = &screen_contexts[binds++];
    return 0;
}

#if CASE >= 37
static u8 planar_draw[GFX_WIDTH * GFX_HEIGHT];
static int planar_rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *pixels, u32 pitch)
{
    if (write) kmemcpy(planar_draw, pixels, pitch * r->h);
    else kmemcpy(pixels, planar_draw, pitch * r->h);
    return 0;
}
static int planar_present(void *ctx, const struct gfx2_rect *r) { return 0; }
static const struct native_ops native = {
    .native_mode=native_mode, .bind_screen=bind_screen, .rows=planar_rows, .present=planar_present
};
#else
static int failed_read(void *ctx, u32 write, const struct gfx2_rect *r, u8 *pixels, u32 pitch)
{
    check(!write && !r->x && !r->y && r->w == GFX_WIDTH && r->h == GFX_HEIGHT &&
          pitch == GFX_WIDTH && pixels != NULL, "capture reads the complete parent DRAW");
    reads++;
    return OS32_ERR_BUSY;
}

static const struct native_ops native = {
    .native_mode=native_mode, .bind_screen=bind_screen, .rows=failed_read
};
#endif

static int start_planar(int legacy, u8 * const *planes, u32 bytes)
{
    starts++;
    return pc98_start_selected_mode(legacy, planes, bytes);
}
#endif

static void setup(unsigned bytes)
{
    mode.height = bytes / mode.pitch;
    provider = (struct gfx_provider){.v1=DISPLAY_FALLBACK_BACKEND,
        .kind=OF_FIXTURE ? LEDGER_SF_OF_FB : LEDGER_SF_PEGC};
#ifdef GF_HANDOFF
    provider.v1 = &alternate;
#endif
    if (CASE == 34) {
        alternate = *provider.v1;
        provider.v1 = &alternate;
    }
    ledger_surfaces[0] = (struct ledger_surface){
        .first=V2P(draw)/PAGE_SIZE,.npages=bytes/PAGE_SIZE,.planes=1,
        .format=GFX_FMT_PACKED8,.backing=LEDGER_SB_RAM,.backend=provider.kind,
        .role=LEDGER_ROLE_CLIENT,.pitch=mode.pitch,
        .width=mode.width,.height=mode.height,
    };
    ledger_surfaces[1] = ledger_surfaces[0];
    ledger_surfaces[1].role = LEDGER_ROLE_DISPLAY;
    ledger_surfaces[1].first = 1;
    ledger_surfaces[1].backing = LEDGER_SB_VRAM;
#if CASE >= 35
    static const GfxMode planar_modes[] = {
        {.width=GFX_WIDTH, .height=GFX_HEIGHT, .pitch=GFX_BPL, .format=GFX_FMT_PLANAR4},
        {.width=GFX_WIDTH, .height=GFX_HEIGHT_200, .pitch=GFX_BPL, .format=GFX_FMT_PLANAR4}
    };
    provider.v1->modes = planar_modes;
    provider.v1->mode_count = 2;
    mode = planar_modes[0];
    provider.kind = LEDGER_SF_PC98;
    provider.display_per_plane = true;
    provider.start_selected_mode = pc98_start_selected_mode;
#if CASE >= 35
    provider.v1->native_ops = &native;
    provider.v1->native_release = release_screen;
    provider.start_selected_mode = start_planar;
#endif
    provider.v1->init = NULL;
    ledger_surfaces[0].npages = MEM_GFX_BB_SIZE / PAGE_SIZE;
    ledger_surfaces[0].backend = provider.kind;
    ledger_surfaces[0].planes = GFX_BB_PLANES;
    ledger_surfaces[0].format = mode.format;
    ledger_surfaces[0].pitch = mode.pitch;
    for (unsigned i = 0; i < GFX_BB_PLANES; ++i)
        ledger_surfaces[0].plane_offset[i] = i * GFX_PLANE_SZ;
    ledger_surfaces[1] = (struct ledger_surface){0};
#if CASE >= 36
    ledger_surfaces[1] = (struct ledger_surface){
        .first=VRAM_PLANE_B / PAGE_SIZE, .npages=(GFX_PLANE_SZ + PAGE_SIZE - 1) / PAGE_SIZE,
        .backend=provider.kind, .role=LEDGER_ROLE_DISPLAY, .backing=LEDGER_SB_VRAM,
        .format=GFX_FMT_PLANAR4, .pitch=GFX_BPL, .planes=1
    };
#endif
#endif
    gfx2_adapters[0] = (struct gfx2_adapter){.heads=1,.flags=GFX2_AF_ACTIVE,.be=&v2,
        .v1=provider.v1,.kind=provider.kind,.provider=&provider};
#if CASE >= 36
    gfx2_adapters[0].caps.connectors = 1;
    provider.fixed_scan = true;
#endif
#ifdef GFX2_PACKED_CORE
    provider.scan_pool = GFX2_POOL_SYSMEM;
    gfx2_adapters[0].heads = 2;
    gfx2_adapters[0].caps.connectors = 1;
    gfx2_adapters[1].index = 1;
    gfx2_adapters[1].kind = LEDGER_SF_PC98;
#endif
    if (CASE != 10) appslot_gui_registration(1);
    u32 a, gen;
    u32 parent_mode = CASE == 22 ? GFX2_ENTER_BUILTIN : 0;
#if CASE >= 35
    parent_mode = CASE == 38 ? 2 : 1;
#elif !defined(GFX2_PACKED_CORE)
    provider.v1->native_ops = &parent_ops;
    provider.v1->native_release = parent_release;
    provider.apply_palette = parent_colors_apply;
#endif
    if (CASE == 5 || CASE == 6) {
        alternate = *provider.v1;
        if (CASE == 6) {
            gfx2_adapters[1] = gfx2_adapters[0];
            gfx2_adapters[1].flags = 0;
            gfx2_adapters[1].index = 1;
        }
        gfx2_adapters[CASE == 5].v1 = provider.v1;
        gfx2_adapters[CASE == 6].v1 = &alternate;
    }
    if (switch_devices) alternate = *provider.v1;
    if (CASE == 30) {
        static GfxMode builtin;
        alternate = *provider.v1;
        builtin = mode;
        builtin.height /= 2;
        provider.v1->modes = &builtin;
        prefer_alternate = 1;
    }
    if (CASE != 10) check(!gfx_enter_for(APP_ID_SHELL, parent_mode, &a, &gen), "parent start");
    AppSlot *child = appslot_at(APP_ID_MIN);
    child->state = APP_STATE_RUNNING;
    child->cpl3 = child->gui = 1;
    child->parent = APP_ID_SHELL;
    child->hdr_flags = OS32X_FLAG_GFX;
    child->exec_gen = 5;
}

static int enter_child(void)
{
    check(!appslot_gfx_arm(1), "parent arm");
    appslot_gfx_commit(APP_ID_MIN);
    owner = APP_ID_MIN;
    appslot_switch_to(owner);
    u32 a, gen;
    if (CASE == 2 || CASE == 22 || CASE == 5)
        return gfx2_display_enter(GFX2_ENTER_BUILTIN | 2, &a, &gen);
    return gfx2_display_enter(CASE == 37 || CASE == 39 ? 2 : 0, &a, &gen);
}

#if CASE == 36
static void check_bound_modeset(void)
{
    static const u32 roles[] = {GFX2_ROLE_DISPLAY, GFX2_ROLE_CLIENT, GFX2_ROLE_DRAW};
    u32 old[3], new[3], rgb = 0xbc2378;
    GFX2_SurfaceDesc desc;
    for (u32 i = 0; i < 3; ++i)
        check(!gfx2_screen_surface(0, 0, roles[i], &old[i]) &&
              !gfx2_surface_desc(old[i], &desc) && desc.h == GFX_HEIGHT, "400-line roles before mode_set");
    struct gfx2_binding *b = &gfx2_active()->head[0].binding;
    gfx2_dirty_mark(b, &(struct gfx2_rect){0, 0, 1, 1});
    palette[2] = (PaletteEntry){11, 2, 7};
    gfx2_pal_set(2, 1, &rgb);
    bb[0][0] = banks[0][0][0] = banks[1][0][0] = 0x80;

    unsigned writes = port_writes;
    mode_rejected = 1;
    check(gfx2_mode_set(0, 0, 1, 2, old[0]) == OS32_ERR_NOSPC &&
          port_writes == writes && !palette_applied && !releases && dirty_frees == 1 &&
          dirty_live == 1 && b->dirty[0] == 0x80 && gfx_current_height == GFX_HEIGHT &&
          !gfx2_screen_surface(0, 0, GFX2_ROLE_DRAW, &new[2]) && new[2] == old[2] &&
          !gfx2_surface_desc(old[2], &desc) && desc.h == GFX_HEIGHT,
          "rejected mode_set preserves old DRAW and returns candidate dirty");

    /* Rejection regenerates the raw aliases using the old mode. */
    for (u32 i = 0; i < 2; ++i)
        check(!gfx2_screen_surface(0, 0, roles[i], &old[i]), "raw roles after rejection");
    mode_rejected = 0;
    check(!gfx2_mode_set(0, 0, 1, 2, old[0]), "bound mode_set from 400 to 200");
    for (u32 i = 0; i < 3; ++i) {
        check(gfx2_surface_desc(old[i], &desc) == OS32_ERR_STALE, "mode_set retires old DISPLAY CLIENT DRAW");
        check(!gfx2_screen_surface(0, 0, roles[i], &new[i]) &&
              !gfx2_surface_desc(new[i], &desc) && desc.h == GFX_HEIGHT_200, "200-line DISPLAY CLIENT DRAW");
    }
    check(binds == 2 && releases == 1 && dirty_frees == 2 && dirty_live == 2 &&
          !b->dirty[0] && !bb[0][0] && !banks[0][0][0] && !banks[1][0][0],
          "successful mode_set returns old DRAW and starts clean");
    check(regen_checks && palette_applied == 1 &&
          !gfx2_palette_get(0, 2, 1, &rgb) && rgb == 0xbb2277,
          "mode_set shadow matches restored RGB444");
    passed();
}
#endif

void _start(void)
{
    setup(CASE == 1 ? FRAME_BYTES : 5 * PAGE_SIZE);
#if CASE == 10
    gui = 0;
    AppSlot *child = appslot_at(APP_ID_MIN);
    child->gui = 0;
    owner = APP_ID_MIN;
    appslot_switch_to(owner);
    u32 a, gen;
    check(!gfx_enter_for(owner, 0, &a, &gen) && gfx_is_started(), "CUI child start");
    KbdPolicySnapshot dst = {.owner = owner, .exec_gen = child->exec_gen};
    check(!input_interrupt_capture(&dst, KBD_POLICY_ACTION_INTERRUPT) &&
          !input_display_restore_drain(), "CUI child interrupt drain");
    check(!gfx_exit_stop(owner, child->exec_gen), "CUI child exit stop");
    appslot_gfx_owner_exit(owner);
    check(!gfx_is_started() && appslot_gfx_owner() == APP_ID_SHELL &&
          stop_calls == 1 && !devres_current(), "CUI child interrupt stops display");
    passed();
#endif
#if CASE == 35
    u32 sid, again;
    check(!gfx2_screen_surface(0, 0, GFX2_ROLE_DRAW, &sid) && binds == 1, "parent bind");
    void *va = NULL;
    u32 pitch = 0;
    check(gfx2_lock(sid, GFX2_LOCK_READONLY, &va, &pitch) == OS32_ERR_NOSYS,
          "bound DRAW read-only lock");
    check(gfx2_unlock(sid) == OS32_ERR_INVAL, "bound DRAW remains idle");
    capacity = 0;
    check(enter_child() == OS32_ERR_NOSPC && !reads && !page_used && dirty_live == 1 &&
          !releases && !dirty_frees && !stop_calls && !faults, "header failure before child start");
    owner = APP_ID_SHELL;
    appslot_switch_to(owner);
    check(!gfx2_screen_surface(0, 0, GFX2_ROLE_DRAW, &again) &&
          again == sid && binds == 1, "parent retains DRAW");
    GFX2_SurfaceDesc desc;
    gui = 0;
    check(!gfx_leave_for(APP_ID_SHELL, 0) && gfx2_surface_desc(sid, &desc) == OS32_ERR_STALE &&
          !dirty_live && dirty_frees == 1 && releases == 1, "CUI leave retires DRAW and returns dirty and context");
    passed();
#elif CASE >= 37
    u32 sid, a, gen, height = CASE == 38 ? 200 : 400;
    check(!gfx2_screen_surface(0, 0, GFX2_ROLE_DRAW, &sid), "planar DRAW");
    u32 bytes = g_backend->bb_size;
    check(gfx_current_height == height && bytes == MEM_GFX_BB_SIZE, "parent dimensions");
    bb[0][bytes-1] = 73;
    planar_draw[640*height-1] = 9;
    palette[2] = (PaletteEntry){11, 2, 7};
    gfx_add_dirty_rect(3, 4, 5, 6);
    typeof(dirty_queue) saved = dirty_queue;
    check(!enter_child() && page_used == 1 && gfx_current_height == 600-height && starts == 2 &&
          switch_hooks == 1 && stop_calls == 1, "explicit child planar mode");
    if (CASE == 39)
        check(!gfx2_display_enter(1, &a, &gen) && gfx_current_height == 400 &&
              switch_hooks == 1 && stop_calls == 2, "child mode retains output");
    kmemset(bb[0], 0, bytes);
    kmemset(planar_draw, 0, sizeof(planar_draw));
    palette[2] = (PaletteEntry){0};
    check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1, "planar resume");
    check(gfx_current_height == height && g_backend->bb_size == bytes &&
          gfx_backend_mode(g_backend)->height == height && gfx_backend_mode(g_backend)->width == 640 &&
          !page_used && gfx2_active()->head[0].binding.alias &&
          palette[2].r == 11 && palette[2].g == 2 && palette[2].b == 7 &&
          saved.count && !dirty_queue.count, "planar image");
    check(starts == 3 + (CASE == 39) && switch_hooks == 2 && stop_calls == starts-1,
          "planar handoff releases fallback twice");
    passed();
#elif CASE == 36
    check_bound_modeset();
#elif !defined(GFX2_PACKED_CORE)
    u32 parent_draw_sid;
    check(!gfx2_screen_surface(gfx2_active()->index, 0, GFX2_ROLE_DRAW, &parent_draw_sid), "WM parent DRAW");
    parent_draw[0] = parent_draw[1] = 7;
#endif
    draw[0] = draw[1] = 7;
    gfx_present();
    draw[0] = 4;
    draw[1] = 5;
    gfx_add_dirty_rect(0, 0, 2, 1);
    gfx_set_palette_hal(0, 11, 0, 0);

    if (CASE == 6) {
        gui = 0;
        u32 a, gen;
        check(gfx2_active()->index == 1 && !gfx_leave_for(APP_ID_SHELL, 1), "return to CUI");
        for (int step = 0; step < 3; ++step) {
            bind_fail = step == 0;
            int rc = gfx_enter_for(APP_ID_SHELL, GFX2_ENTER_BUILTIN, &a, &gen);
            check(rc == (step ? 0 : OS32_ERR_IO) && selected_pref == 1, "CUI builtin enter");
            if (step) check(a == 0 && gfx2_active()->index == 0, "CUI builtin adapter");
            if (step == 1) check(!gfx_leave_for(APP_ID_SHELL, a), "CUI leave");
            if (step == 2) check(!gfx_exit_stop(APP_ID_SHELL, 1), "CUI exit");
            check(!bound && g_backend == &alternate, "CUI selection restored");
            check(gfx2_active()->index == 1 && gfx2_active()->v1 == g_backend,
                  "CUI active adapter restored");
            unsigned clients = 0;
            for (unsigned i = 0; i < GFX2_MAX_SURFACES; ++i)
                if (gfx2_surfs[i].role == GFX2_ROLE_CLIENT) {
                    check(gfx2_surfs[i].adapter == 1, "CUI CLIENT adapter");
                    ++clients;
                }
            check(clients == 1 && bb[0] == draw, "CUI CLIENT restored");
            check(!gfx_enter_for(APP_ID_SHELL, 0, &a, &gen) && selected_pref == 5 &&
                  g_backend == &alternate && !gfx_leave_for(APP_ID_SHELL, a), "next default enter");
        }
        gfx_prepare_backend();
        check(devres_current() && !gfx_started && !appslot_gui_present_ok(),
              "prepared shell has no display access");
        check(!gfx_exit_stop(APP_ID_SHELL, 1) && !devres_current(),
              "shell exit cancels preparation");
        appslot_switch_to(APP_ID_MIN);
        bind_fail = 1;
        check(gfx2_display_enter(GFX2_ENTER_BUILTIN, &a, &gen) == OS32_ERR_IO &&
              appslot_gfx_owner() == APP_ID_SHELL && !devres_current(),
              "failed CUI start cancels fresh claim");
        passed();
    }
    if (CASE == 1) {
        unsigned parent_heap = heap_used;
        check(!enter_child(), "300 KiB fullscreen acquisition");
        const unsigned allocated = page_used;
        check(allocated == 1 && heap_used == parent_heap,
              "page-backed parent snapshot");
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1 && !page_used && heap_used == parent_heap,
              "snapshot pages returned after exit");
        appslot_gfx_owner_exit(APP_ID_MIN);
        appslot_switch_to(APP_ID_SHELL);
        unsigned stopped = stop_calls;
        u8 prior_scan = scan[0];
        capacity = allocated - 1;
        check(enter_child() == OS32_ERR_NOSPC && !page_used && stop_calls == stopped &&
              appslot_gfx_owner() == APP_ID_SHELL && scan[0] == prior_scan,
              "snapshot allocation failure preserves the running parent");
        appslot_switch_to(APP_ID_SHELL);
        capacity = allocated;
        check(!enter_child() && page_used == allocated, "page budget can be reused");
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1 && !page_used,
              "reused pages returned");
    }
#if CASE == 9 && defined(OBSERVE_PARENT)
    else if (CASE == 9) {
        struct gfx2_adapter *a = gfx2_active();
        a->heads = 2;
        a->head[1].mode_id = a->head[0].mode_id;
        u32 secondary;
        check(!gfx2_screen_surface(0,1,GFX2_ROLE_DRAW,&secondary), "second parent DRAW");
        second_draw[0] = 37;
        fail_layer = 1;
        check(enter_child() == OS32_ERR_NOSPC && fail_layer == -1 && !page_used &&
              stop_calls == 1 && returned[0] == 2 && returned[1] == 1 &&
              !dirty_queue.count &&
              a->head[0].binding.alias && a->head[1].binding.alias && unparks == 1,
              "partial exchange rollback");
    }
#endif
    else if (CASE == 8) {
        grant_fail = 1;
        check(enter_child() == OS32_ERR_IO && !page_used && stop_calls == 1 &&
              !faults && !dirty_queue.count && palette[0].r == 11,
              "child publication rollback");
    } else if (CASE == 34) {
        u32 parent, child, restored;
        u32 old_draw_sid = gfx2_active()->head[0].binding.alias->sid;
        check(!gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &parent) && inits == 1 &&
              probes == 1 && selections == 1 && !restores, "stable parent");
        struct gfx2_surf *client = gfx2_find_alias(0,0,GFX2_ROLE_CLIENT);
        struct gfx2_surf *display = gfx2_find_alias(0,0,GFX2_ROLE_DISPLAY);
        ledger_surfaces[0].lease_count = ledger_surfaces[1].lease_count = 1;
        client->state = GFX2_ST_LOCKED_RO;
        display->state = GFX2_ST_LOCKED_RW;
        check(!enter_child() && !gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &child) &&
              child != parent && inits == 1 && !stop_calls && !switch_hooks &&
              selections == 1 && probes == 1 && !restores, "child reuses provider");
        check(!ledger_surfaces[0].lease_count && !ledger_surfaces[1].lease_count &&
              client->state == GFX2_ST_IDLE && display->state == GFX2_ST_IDLE &&
              !dirty_queue.count && !palette[0].r &&
              gfx2_active()->head[0].binding.alias && gfx2_active()->head[0].binding.alias->sid != old_draw_sid,
              "child roles, DRAW and palette");
        check(!gfx2_display_leave(0) && devres_current() && stop_calls == 1 && !switch_hooks,
              "child stopped once");
        unsigned queries = key_queries;
        check(!gfx_exit_stop(APP_ID_MIN, 5) && stop_calls == 1 && queries == key_queries,
              "exit uses cached stop");
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1 && stop_calls == 1 &&
              inits == 2 && selections == 1 && probes == 1 && !restores && !switch_hooks && devres_current(),
              "parent reuses provider");
        appslot_gfx_owner_exit(APP_ID_MIN);
        appslot_switch_to(APP_ID_SHELL);
        check(!gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &restored) &&
              restored != parent && restored != child, "new parent CLIENT");
    } else if (CASE == 2 || CASE == 22) {
        u32 parent_sid, child_sid, restored_sid;
        check(!gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &parent_sid), "parent CLIENT");
        if (switch_devices) check(g_backend == &alternate && devres_current() == LEDGER_OWNER_GFX, "external parent");
        check(!enter_child(), "small fullscreen acquisition");
        if (switch_devices) check(g_backend == DISPLAY_FALLBACK_BACKEND && devres_current() == LEDGER_MAX_OWNERS, "builtin child");
        check(selected_pref == (OF_FIXTURE ? 0 : 1), "boot display preference");
        check(!gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &child_sid) &&
              child_sid != parent_sid, "child CLIENT sid generation");
        draw[0] = draw[1] = 9;
        gfx_present();
        unsigned count = presents;
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1, "parent restored");
        if (switch_devices) check(g_backend == &alternate && switch_hooks == 2 && selections == 3 &&
                             restores == 1 && devres_current() == LEDGER_OWNER_GFX, "parent reacquired");
        check(selected_pref == display_provider_preference(), "parent preference");
        check(presents == count && gfx2_active()->head[0].binding.alias &&
              !dirty_queue.count && palette[0].r == 11, "parent ready for WM repaint");
        appslot_gfx_owner_exit(APP_ID_MIN);
        appslot_switch_to(APP_ID_SHELL);
        check(DISPLAY_V1_PRESENT_OK() && !gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &restored_sid) &&
              restored_sid != parent_sid && restored_sid != child_sid, "restored parent grant and new CLIENT sid");
        draw[0] = 4; draw[1] = 5;
        u8 neighbor = scan[1];
        gfx_present_rect(0, 0, 1, 1);
        check(scan[0] == 4 && scan[1] == neighbor && draw[1] == 5, "partial present preserves pending neighbor");
    }
#if OF_FIXTURE
    else if (CASE == 3) {
        pm_text_was_up = 1;
        gui = 0;
        check(!gfx_leave_for(APP_ID_SHELL, 0) && restore_calls == 1 && cui && bound,
              "shell explicit close restored CUI");
        check(!gfx_exit_stop(APP_ID_SHELL, 1) && restore_calls == 1 && bound &&
              gfx2_adapters[0].head[0].scan_sid == 1 && !stop_calls,
              "CUI scanout survives shell exit");
        check(!devres_current() && !start_display(0, NULL) && devres_current(), "direct re-entry");
        cui = 0;
        check(!gfx_exit_stop(APP_ID_SHELL, 2) && restore_calls == 2 && bound &&
              gfx2_adapters[0].head[0].scan_sid == 1 && stop_calls == 1,
              "shell exit without close restores CUI once");
    } else if (CASE == 31) {
        pm_text_was_up = 1;
        gui = 0;
        bind_fail = 2;
        check(!gfx_leave_for(APP_ID_SHELL, 0) && bind_fail == 1 && !restore_calls && !cui,
              "failed CUI bind does not reenter fallback");
    }
#endif
    else if (CASE == 4) {
        check(!enter_child(), "small fullscreen acquisition");
        u32 sid;
        GFX2_SurfaceDesc desc;
        check(!gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &sid) &&
              !gfx2_surface_desc(sid, &desc), "child old sid before leave");
        check(!gfx2_display_leave(0), "child leave");
        check(gfx2_surface_desc(sid, &desc) == OS32_ERR_STALE &&
              gfx2_mode_set(0, 0, 1, 1, sid) == OS32_ERR_BUSY, "child grant closed at leave");
        u32 a, gen;
        check(gfx2_display_enter(0, &a, &gen) == OS32_ERR_BUSY, "stopped child cannot reuse");
        check(!gfx2_display_leave(0), "duplicate leave uses stop evidence");
        check(!gfx_exit_stop(APP_ID_MIN, 5) && stop_calls == 1, "cached stop evidence");
    } else if (CASE == 7) {
        check(!enter_child(), "small fullscreen acquisition");
        stop_fail = 1;
        check(gfx_exit_stop(APP_ID_MIN, 5) == OS32_ERR_IO, "child stop IO");
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == OS32_ERR_IO && faults == 1 &&
              !heap_used && !page_used, "failed session releases detached snapshot");
        stop_fail = 0;
        gfx2_adapter_recovered(gfx2_adapters);
        appslot_gfx_owner_exit(APP_ID_MIN);
        owner = APP_ID_SHELL;
        appslot_switch_to(owner);
        u32 sid;
        check(!start_display(0, NULL) && !gfx2_screen_surface(0, 0, GFX2_ROLE_DRAW, &sid) && !enter_child(), "new handoff after provider recovery");
    } else if (CASE == 23 || CASE == 24 || CASE == 25) {
        check(!enter_child(), "small fullscreen acquisition");
        u32 sid;
        GFX2_SurfaceDesc desc;
        check(!gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &sid) &&
              !gfx2_surface_desc(sid, &desc), "live child CLIENT before restore failure");
        bind_fail = CASE == 23;
        grant_fail = CASE == 24;
        refuse_base = CASE == 25;
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == OS32_ERR_IO,
              "bind, grant or scratch allocation failure suppresses restored notification");
        check(!devres_current() && !page_used && faults == 1, "restore failure releases page allocation");
        appslot_gfx_owner_exit(APP_ID_MIN);
        appslot_switch_to(APP_ID_SHELL);
        check(!DISPLAY_V1_PRESENT_OK(), "failed restore revokes grant");
        check(gfx2_surface_desc(sid, &desc) == OS32_ERR_STALE &&
              gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &sid) != 0,
              "failed restore unpublishes screen aliases");
    } else if (CASE == 32) {
        check(gfx_is_started() && enters == 1, "display active before reinitialization");
        appslot_gfx_access(0);
        rebind_fail = 1;
        check(start_display(0, NULL) == OS32_ERR_IO && !gfx_is_started() && enters == 1,
              "failed final rebind clears the active state");
    } else if (CASE == 33) {
        owner = APP_ID_MIN;
        appslot_switch_to(owner);
        gfx_kapi_init();
        check(claim_error && !kstrcmp(claim_error, "Error: gfx_init without GFX reservation\n") &&
              appslot_gfx_owner() == APP_ID_SHELL && !page_used &&
              !appslot_at(owner)->abort_req, "declared child without reservation is busy");
    } else if (CASE == 29 || CASE == 30) {
        check(!appslot_gfx_arm(1), "parent arm");
        appslot_gfx_commit(APP_ID_MIN);
        AppSlot *child = appslot_at(APP_ID_MIN);
        appslot_switch_to(APP_ID_MIN);
        child->exec_gen++;
        u32 a, gen;
        check(gfx2_display_enter(0, &a, &gen) == OS32_ERR_BUSY &&
              appslot_gfx_owner() == APP_ID_SHELL, "reject stale child generation");
        child->exec_gen--;
        if (CASE == 29) {
            appslot_park_poll_commit();
            check(!appslot_resume_check(APP_ID_MIN) &&
                  appslot_gfx_owner() == APP_ID_SHELL, "child parked before acquisition");
            appslot_resume_commit(APP_ID_MIN);
            gfx_kapi_init();
            check(appslot_gfx_owner() == APP_ID_MIN && page_used, "old init consumes reservation");
        } else {
            check(!gfx2_display_enter(0, &a, &gen), "new enter consumes reservation");
        }
        u32 grant, again, active_gen = gfx2_active()->gen;
        check(!appslot_gfx_resource_snapshot(APP_ID_MIN, &grant), "child grant");
        if (CASE == 29)
            check(!gfx2_display_enter(0, &a, &gen), "new enter reuses legacy session");
        else {
            claim_error = NULL;
            gfx_kapi_init();
            check(!claim_error, "legacy init reuses new session");
        }
        check(appslot_gfx_owner() == APP_ID_MIN && page_used && !stop_calls &&
              gfx2_active()->gen == active_gen &&
              !appslot_gfx_resource_snapshot(APP_ID_MIN, &again) && again == grant,
              "same mode keeps parent and grant");
        AppSlot *other = appslot_at(APP_ID_MIN + 1);
        *other = *child;
        appslot_switch_to(APP_ID_MIN + 1);
        check(gfx2_display_enter(0, &a, &gen) == OS32_ERR_BUSY, "different child");
        appslot_switch_to(APP_ID_MIN);
        ledger_surfaces[0].closing = 1;
        check(gfx2_display_enter(0, &a, &gen) == OS32_ERR_INVAL &&
              appslot_gfx_owner() == APP_ID_MIN && appslot_gui_present_ok() &&
              !stop_calls && gfx2_active()->gen == active_gen, "reject without stopping");
        ledger_surfaces[0].closing = 0;
        if (CASE == 30) {
            check(!gfx2_display_enter(GFX2_ENTER_BUILTIN | 2, &a, &gen) &&
                  g_backend == DISPLAY_FALLBACK_BACKEND && gfx_current_height == mode.height / 2 &&
                  page_used && stop_calls == 1,
                  "child changes display");
            prefer_alternate = 0;
            check(!gfx_exit_stop(APP_ID_MIN, 5) && !devres_current(), "child exit before resume");
        }
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1, "handoff exited");
        if (CASE == 30)
            check(g_backend == &alternate && gfx_backend_mode(g_backend) == &mode &&
                  devres_current() && !page_used, "saved parent despite preference change");
    } else if (CASE == 5 || CASE == 27 || CASE == 28) {
        bind_fail = CASE == 28 ? 2 : 1;
        check(enter_child() == OS32_ERR_IO && !page_used, "failed child start releases snapshot");
        check(appslot_gfx_owner() == APP_ID_SHELL, "failed child start returns ownership");
        appslot_switch_to(APP_ID_SHELL);
        if (CASE == 5) {
            u32 sid;
            check(gfx2_active() == &gfx2_adapters[0] && gfx2_active()->v1 == &alternate &&
                  g_backend == &alternate && palette[0].r == 11 && DISPLAY_V1_PRESENT_OK() &&
                  !gfx2_screen_surface(0, 0, GFX2_ROLE_DRAW, &sid), "builtin rollback grant");
        } else if (CASE == 27) {
#ifdef OBSERVE_PARENT
            check(unparks == 1, "cancelled start restores layers once");
#endif
            check(!faults && !dirty_queue.count && palette[0].r == 11 &&
                  DISPLAY_V1_PRESENT_OK(), "rollback restores physical parent grant");
            appslot_switch_to(APP_ID_MIN);
            u32 a, gen;
            check(gfx2_display_enter(0, &a, &gen) == OS32_ERR_BUSY && !page_used,
                  "rollback does not return a consumed reservation");
        } else {
            check(faults == 1 && !DISPLAY_V1_PRESENT_OK(), "rollback failure requests CUI");
        }
    }
    passed();
}
