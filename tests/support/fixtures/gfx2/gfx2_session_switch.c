/* Hardware, memory budget and console endpoints for the real display entry points. */
#include "sys/hal/gfx/gfx_core.c"
#include "sys/dev/video/of_fb/of_fb_kind.h"
#include "sys/fs/fd_redirect.h"
#include "tests/support/fixtures/fm_control/check.h"

#if CASE >= 34
#include "gfx_dirty.h"
#include "pc98.h"
#include "sys/platform/pc98/video/pc98_video.h"
#include "sys/platform/pc98/video/splash_raster.h"
#endif

enum { FRAME_BYTES = 640 * 480, HEAP_BYTES = 192 * 1024 };
static u8 draw[FRAME_BYTES] __attribute__((aligned(PAGE_SIZE)));
static u8 scan[FRAME_BYTES];
static u8 scratch[FRAME_BYTES * 2 + 2 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
#if CASE >= 35
static u8 dirty_storage[2][GFX_BPL * GFX_HEIGHT];
static unsigned dirty_live, dirty_frees;
#endif
static unsigned heap_used, page_used, capacity = sizeof(scratch) / PAGE_SIZE;
static unsigned owner = APP_ID_SHELL, stop_calls, faults;
static int gui = 1, cui, bound, restore_calls, bind_fail, stop_fail, grant_fail, present_fail;
static int rebind_fail;
static unsigned enters;
static const char *claim_error;
static unsigned present_owner_at_transfer, presents;
static struct addrspace as;
static PaletteEntry palette[16];
static struct gfx_provider provider;
static GfxMode mode = {.width=640, .height=480, .pitch=640, .format=GFX_FMT_PACKED8};
unsigned input_test_irq;
u32 gfx_surface_unready;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];

#if CASE >= 34
static u8 banks[2][GFX_BB_PLANES][GFX_PLANE_SZ];
static u8 parent_scan[GFX_BB_PLANES][GFX_PLANE_SZ];
static u16 chars[TVRAM_COLS * TVRAM_ROWS], attrs[TVRAM_COLS * TVRAM_ROWS];
static int visible_page, access_page;
static unsigned phase, pram_count;
static unsigned replay_flips;
static u8 parent_pram[GDC_PRAM_BYTES];
static u8 pram[GDC_PRAM_BYTES];
#if CASE == 36
static unsigned port_writes, palette_defaults, palette_applied, regen_checks;
static int mode_rejected, check_palette_order;
#endif

static void port(unsigned reg, unsigned value)
{
#if CASE == 36
    ++port_writes;
#endif
    if (reg == GDC_DISP_PAGE) {
        int next = value == GDC_PAGE_1;
        if (replay_flips && next != visible_page) {
            for (unsigned i = 0; i < sizeof(pram); i++)
                check(pram[i] == parent_pram[i], "parent SAD before replay flip");
            replay_flips--;
        }
        visible_page = next;
    }
    if (reg == GDC_ACCESS_PAGE) access_page = value == GDC_PAGE_1;
    if (reg == GDC_GFX_CMD && value == GDC_CMD_SCROLL) pram_count = 0;
    if (reg == GDC_GFX_PARAM && pram_count < sizeof(pram)) pram[pram_count++] = value;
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
void display_scroll(int y, int height, int flip, int page) { __builtin_trap(); }
void display_flip_pages(int display, int access) { __builtin_trap(); }
#endif

static void initialize(void)
{
    bound = 1;
    kmemset(scan, 0, mode.pitch * mode.height);
    kmemset(draw, 0, mode.pitch * mode.height);
    dirty_queue.count = prev_dirty.count = 0;
}

static void present(int x, int y, int w, int h)
{
    if (!bound || present_fail) return;
    present_owner_at_transfer = appslot_gfx_owner();
    presents++;
    for (int row = y; row < y + h; ++row)
        kmemcpy(scan + row * mode.pitch + x, draw + row * mode.pitch + x, w);
    gfx_counters.commits++;
}

static void set_palette(int first, int count, const u8 *rgb)
{
    for (int i = 0; i < count; ++i)
        palette[first + i] = (PaletteEntry){rgb[3*i], rgb[3*i+1], rgb[3*i+2]};
}

#if CASE == 36
static int apply_legacy_palette(void *ctx, u32 first, u32 count, const u32 *rgb)
{
    u8 rgb444[16 * 3];
    check(first == 0 && count == 16 && rgb[2] == 0xbb2277 &&
          palette_defaults == 2 && !palette[2].r && !regen_checks,
          "restore RGB444 after start and before regeneration");
    for (u32 i = 0; i < count; ++i) {
        rgb444[3*i] = (rgb[i] >> 16 & 255) / 17;
        rgb444[3*i+1] = (rgb[i] >> 8 & 255) / 17;
        rgb444[3*i+2] = (rgb[i] & 255) / 17;
    }
    set_palette(first, count, rgb444);
    ++palette_applied;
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
static void shutdown(void) { bound = 0; cui = 0; }
#endif
static void enter(void) { enters++; }
#if OF_FIXTURE
GfxBackend gfx_backend_of_fb =
#else
GfxBackend gfx_backend_pc98 =
#endif
    {.name="fixture", .mode_count=1, .modes=&mode,
    .init=initialize, .shutdown=shutdown, .enter=enter, .present_rect=present, .set_palette=set_palette};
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
    return gfx2_v1_enum_head(provider.v1, head, out);
}
#if CASE == 36
static int enum_conn(void *ctx, u32 conn, GFX2_ConnectorInfo *out)
{
    return gfx2_v1_enum_conn(provider.v1, conn, out);
}
#endif
static int enum_mode(void *ctx, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    return gfx2_v1_enum_mode(provider.v1, head, fmt, index, out);
}
#ifdef GFX2_PACKED_CORE
static GfxBackendV2 v2 = {.stop=stop, .enum_head=enum_head, .enum_mode=enum_mode,
#else
static const GfxBackendV2 v2 = {.stop=stop, .enum_head=enum_head, .enum_mode=enum_mode,
#endif
#if CASE == 36
    .palette=apply_legacy_palette, .enum_conn=enum_conn,
#endif
};

const struct gfx_provider *display_provider_for(const GfxBackend *be) { return &provider; }
int display_provider_preference(void) { return 0; }
GfxBackend *display_provider_select(int pref, int legacy, display_select_mode_fn select)
{
    select(DISPLAY_FALLBACK_BACKEND, legacy);
    return DISPLAY_FALLBACK_BACKEND;
}
u32 display_provider_ledger(const GfxBackend *be) { return provider.kind; }
int display_provider_client_before_init(const GfxBackend *be) { return 0; }
int display_provider_idle_safe(int pref) { return CASE >= 34; }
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
int lease_cancel_surface(u32 sid) { return 0; }
u32 paging_current_cr3(void) { return 0; }
u32 paging_kernel_pd_phys(void) { return 0; }
void paging_load_cr3(u32 p) {}
void fd_redirect_save(FdRedirectState *state) {}
void fd_redirect_restore(const FdRedirectState *state) {}
void fd_redirect_clear_state(FdRedirectState *state) {}
void palette_shadow_reset(void) { kmemset(palette, 0, sizeof(palette)); }
const PaletteEntry *palette_get_all(void) { return palette; }
void palette_set(int idx, u8 r, u8 g, u8 b) { }
void palette_shadow_set(int idx, u8 r, u8 g, u8 b) { palette[idx] = (PaletteEntry){r, g, b}; }
#if CASE != 36 && !defined(GFX2_PACKED_CORE)
/* Read only by the packed parent snapshot, which these cases never take. */
u32 gfx2_pal[256];
void gfx2_pal_set(u32 first, u32 count, const u32 *rgb) { __builtin_trap(); }
void gfx2_pal_reset16(void) {}
void gfx2_pal_set_v1(int first, int count, const u8 *rgb) {}
#endif
void gfx_policy_reeval(void) {}
int con_sink_is_enabled(void) { return gui; }
int res_owner_get(void) { return owner; }
void res_owner_set(int id) { owner = id; }
int input_display_restore_lock(unsigned *flags) { *flags = 0; return 0; }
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
static u8 layer_heap[8][HEAP_BYTES] __attribute__((aligned(16)));
static u8 bases[4][FRAME_BYTES * 4] __attribute__((aligned(PAGE_SIZE)));
static unsigned layer_used[8], base_used[4], layer_live, base_live;
int __real_layer_head_new(struct gfx2_adapter *, u32, struct gfx2_binding *);
int __wrap_layer_head_new(struct gfx2_adapter *a, u32 head, struct gfx2_binding *b)
{
    taking_layer = 1;
    int rc = __real_layer_head_new(a, head, b);
    taking_layer = 0;
    return rc;
}

void *kmalloc(u32 bytes)
{
    if (taking_layer) {
        for (unsigned i = 0; i < 8; ++i) if (!layer_used[i] && bytes <= sizeof(layer_heap[i])) {
            layer_used[i] = bytes;
            ++layer_live;
            return layer_heap[i];
        }
        return NULL;
    }
#if CASE >= 35
    for (unsigned i = 0; i < 2; ++i) {
        if (bytes > sizeof(dirty_storage[i]) || (dirty_live & (1u << i))) continue;
        dirty_live |= 1u << i;
        return dirty_storage[i];
    }
    return NULL;
#else
    if (bytes > HEAP_BYTES - heap_used) return NULL;
    heap_used += bytes;
#ifdef GFX2_PACKED_CORE
    static u8 heap[HEAP_BYTES];
    return heap + heap_used - bytes;
#else
    return scratch;
#endif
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
    for (unsigned i = 0; i < 2; ++i) {
        if (p != dirty_storage[i]) continue;
        check(dirty_live & (1u << i), "dirty storage returned once");
        dirty_live &= ~(1u << i);
        ++dirty_frees;
        return;
    }
    check(0, "returned allocation belongs to DRAW dirty storage");
#else
#ifdef GFX2_PACKED_CORE
    extern unsigned packed_frees;
    if (p) packed_frees++;
#else
    heap_used = 0;
#endif
#endif
}
u32 pgalloc_arena_end(void) { return ~0u; }
int pgalloc_alloc_n_owner(u32 who, int n, u32 first, u32 end, u32 flags, u32 *pfn)
{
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
#ifdef GFX2_PACKED_CORE
struct gfx2_adapter *gfx2_active(void) { return gfx2_adapters[0].flags & GFX2_AF_ACTIVE ? gfx2_adapters : &gfx2_adapters[1]; }
#else
struct gfx2_adapter *gfx2_active(void) { return gfx2_adapters; }
#endif
struct gfx2_adapter *gfx2_adapter_get(u32 i) { return i ? NULL : gfx2_adapters; }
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
void gfx2_adapter_lost(struct gfx2_adapter *a, int held) { a->state = GFX2_AD_LOST_HELD; }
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
#if CASE < 34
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
int gfx2_check_exec(struct gfx2_adapter *a, const struct gfx2_exec *e, u32 *how) { __builtin_trap(); }
int gfx2_emit_hw(struct gfx2_adapter *a, const struct gfx2_exec *e, bool batch) { __builtin_trap(); }
int gfx2_fence_wait_k(struct gfx2_adapter *a, u32 f, u32 dl) { __builtin_trap(); }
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
#include "sys/platform/powermac/console_text.c"
#include "sys/dev/video/of_fb/backend_of_fb.h"

int of_fb_ready(void) { return bound && !grant_fail; }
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
    restore_calls++;
    return 0;
}
void pm_console_detach(void) {}
void kcg_file_unload(void) {}
void kprintf(u8 attr, const char *format, ...) {}
const struct pm_rh_colors *pm_rh_full_colors(void)
{
    static const struct pm_rh_colors colors = {0};
    return &colors;
}
#include GFX2_PROVIDER_BODY
#endif

static int read_scan(u8 *pixels, u32 bytes)
{
    kmemcpy(pixels, scan, bytes);
    return 0;
}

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
        .kind=OF_FIXTURE ? GFX2_KIND_OF_FB : LEDGER_SF_PEGC,
        .session_read_scan=CASE == 1 ? NULL : read_scan};
    ledger_surfaces[0] = (struct ledger_surface){
        .first=V2P(draw)/PAGE_SIZE,.npages=bytes/PAGE_SIZE,.planes=1,
        .format=GFX_FMT_PACKED8,.backing=LEDGER_SB_RAM,.backend=provider.kind,
        .role=LEDGER_ROLE_CLIENT,.pitch=mode.pitch,
    };
    ledger_surfaces[1] = ledger_surfaces[0];
    ledger_surfaces[1].role = LEDGER_ROLE_DISPLAY;
    ledger_surfaces[1].first = 1;
    ledger_surfaces[1].backing = LEDGER_SB_VRAM;
#if CASE >= 34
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
    provider.session_read_scan = pc98_session_read_scan;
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
#if CASE == 36
    ledger_surfaces[1] = (struct ledger_surface){
        .first=VRAM_PLANE_B / PAGE_SIZE, .npages=(GFX_PLANE_SZ + PAGE_SIZE - 1) / PAGE_SIZE,
        .backend=provider.kind, .role=LEDGER_ROLE_DISPLAY, .backing=LEDGER_SB_VRAM,
        .format=GFX_FMT_PLANAR4, .pitch=GFX_BPL, .planes=1
    };
#endif
#endif
    gfx2_adapters[0] = (struct gfx2_adapter){.heads=1,.flags=GFX2_AF_ACTIVE,.be=&v2,
        .v1=provider.v1,.kind=provider.kind,.provider=&provider};
#if CASE == 36
    gfx2_adapters[0].caps.connectors = 1;
    provider.fixed_scan = true;
#endif
#ifdef GFX2_PACKED_CORE
    provider.scan_pool = GFX2_POOL_SYSMEM;
    gfx2_adapters[0].heads = 2;
    gfx2_adapters[0].caps.connectors = 1;
    gfx2_adapters[1].index = 1;
    gfx2_adapters[1].kind = GFX2_KIND_PC98;
#endif
    appslot_gui_registration(1);
    u32 a, gen;
    u32 parent_mode = 0;
#if CASE >= 34
    parent_mode = PARENT_HEIGHT == GFX_HEIGHT_200 ? 2 : 1;
#endif
    check(!gfx_enter_for(APP_ID_SHELL, parent_mode, &a, &gen), "parent start");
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
    return gfx2_display_enter(0, &a, &gen);
}

#if CASE == 34
static void check_planar_parent(void)
{
    const int origin = PARENT_ORIGIN;
    check(gfx_current_height == PARENT_HEIGHT, "parent mode height");
    unsigned first = origin * GFX_BPL;
    unsigned second = (origin + 1) % PARENT_HEIGHT * GFX_BPL;
    gfx_hardware_scroll(origin);
    bb[0][0] = 0x80;
    bb[0][GFX_BPL] = 0x40;
    gfx_add_dirty_rect(0, 0, 32, 2);
    gfx_present_dirty();
    if (origin == PARENT_HEIGHT - 1) gfx_present_dirty(); /* Return with DP=1. */
    if (origin == 137) gfx_hardware_scroll(0); /* Program SAD on page 1, then flip. */
    bb[1][40] = 0x80;
    gfx_add_dirty_rect(320, 0, 32, 1);
    gfx_present_dirty();
    check(banks[visible_page][0][first] == 0x80 && banks[visible_page][0][second] == 0x40,
          "physical rows before child");
    int front = visible_page, back = access_page;
    int sad_base = origin == 137 ? PARENT_HEIGHT * GFX_WPL : 0;
    check(front == (origin == PARENT_HEIGHT - 1) && back == (front ^ 1),
          "DP/WP before child");
    check(pram_count == sizeof(pram) &&
          (pram[0] | pram[1] << 8) == sad_base + origin * GFX_WPL &&
          (pram[4] | pram[5] << 8) == sad_base,
          "SAD before child");
    int line_repeat = GFX_HEIGHT / PARENT_HEIGHT;
    check((pram[2] >> 4 | pram[3] << 4) == (PARENT_HEIGHT - origin) * line_repeat &&
          (pram[6] >> 4 | pram[7] << 4) == origin * line_repeat, "SL before child");
    kmemcpy(parent_pram, pram, sizeof(parent_pram));
    kmemcpy(parent_scan, banks[front], sizeof(parent_scan));
    bb[1][40] = 0x40; /* An unregistered change inside the old prev_dirty. */
    bb[2][60] = 0x80;
    gfx_add_dirty_rect(480, 0, 32, 1);
    check(!enter_child(), "planar child enter");
    check(!gfx2_display_leave(0), "planar child leave");
    replay_flips = 2;
    check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1, "planar parent restore");
    check(!replay_flips && gfx_current_height == PARENT_HEIGHT, "parent replay and height");
    appslot_gfx_owner_exit(APP_ID_MIN);
    owner = APP_ID_SHELL;
    appslot_switch_to(owner);
    check(vram_scroll_y == origin && pram_count == sizeof(pram), "restore scroll origin");
    for (unsigned i = 0; i < sizeof(pram); ++i)
        check(pram[i] == parent_pram[i], "restore SAD and SL");
    check(visible_page == front && access_page == back && gfx_display_page == front &&
          gfx_flip_enabled, "restore DP/WP and flip");
    check(banks[front][0][first] == 0x80 && banks[front][0][second] == 0x40,
          "restore physical row order");
    check(banks[front][1][first + 40] == 0x80 && !banks[front][2][first + 60],
          "restore uses committed pixels");
    check(bb[1][40] == 0x40 && bb[2][60] == 0x80 &&
          dirty_queue.count == 1 && gfx_dirty_at(&dirty_queue, 0)->x == 480,
          "restore preserves uncommitted CLIENT and dirty");
    for (unsigned plane = 0; plane < GFX_BB_PLANES; ++plane)
        for (unsigned i = 0; i < GFX_PLANE_SZ; ++i)
            check(banks[0][plane][i] == parent_scan[plane][i] &&
                  banks[1][plane][i] == parent_scan[plane][i], "restore both banks");
    int previous = prev_dirty.count;
    gfx_present_dirty();
    check(banks[visible_page][2][first + 60] == 0x80, "x=480 present after restore");
    check(banks[visible_page][0][first] == 0x80 && banks[visible_page][0][second] == 0x40,
          "committed rows survive x=480 present");
    check(banks[visible_page][1][first + 40] == 0x80, "x=320 committed pixel survives x=480 present");
    check(previous == 0, "parent previous dirty survived restore");
    passed();
}
#endif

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
#if CASE == 35
    u32 sid, again;
    check(!gfx2_screen_surface(0, 0, GFX2_ROLE_DRAW, &sid) && binds == 1, "parent bind");
    void *va = NULL;
    u32 pitch = 0;
    check(gfx2_lock(sid, GFX2_LOCK_READONLY, &va, &pitch) == OS32_ERR_NOSYS,
          "bound DRAW read-only lock");
    check(gfx2_unlock(sid) == OS32_ERR_INVAL, "bound DRAW remains idle");
    unsigned before = starts;
    check(enter_child() == OS32_ERR_IO && reads == 1 && !page_used && dirty_live == 1 &&
          !releases && !dirty_frees &&
          starts == before && !stop_calls && !faults, "capture failure before child start");
    owner = APP_ID_SHELL;
    appslot_switch_to(owner);
    check(!gfx2_screen_surface(0, 0, GFX2_ROLE_DRAW, &again) &&
          again == sid && binds == 1, "parent retains DRAW");
    GFX2_SurfaceDesc desc;
    gui = 0;
    check(!gfx_leave_for(APP_ID_SHELL, 0) && gfx2_surface_desc(sid, &desc) == OS32_ERR_STALE &&
          !dirty_live && dirty_frees == 1 && releases == 1, "CUI leave retires DRAW and returns dirty and context");
    passed();
#elif CASE == 36
    check_bound_modeset();
#elif CASE == 34
    check_planar_parent();
#endif
    draw[0] = draw[1] = 7;
    gfx_present();
    draw[0] = 4;
    draw[1] = 5;
    gfx_add_dirty_rect(0, 0, 2, 1);
    gfx_set_palette_hal(0, 11, 0, 0);

    if (CASE == 1) {
        check(!enter_child(), "300 KiB fullscreen acquisition");
        const unsigned allocated = page_used;
        check(allocated >= FRAME_BYTES / PAGE_SIZE && allocated <= capacity && !heap_used,
              "page-backed parent snapshot");
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1 && !page_used && !heap_used,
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
    } else if (CASE == 2 || CASE == 22) {
        u32 parent_sid, child_sid, restored_sid;
        check(!gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &parent_sid), "parent CLIENT");
        u32 draw_sid;
        check(gfx2_screen_surface(0, 0, GFX2_ROLE_DRAW, &draw_sid) == OS32_ERR_NOSYS,
              "raw provider has no DRAW");
        check(!enter_child(), "small fullscreen acquisition");
        check(!gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &child_sid) &&
              child_sid != parent_sid, "child CLIENT sid generation");
        draw[0] = draw[1] = 9;
        gfx_present();
        unsigned count = presents;
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1, "parent restored");
        check(presents == count + 1 && present_owner_at_transfer == APP_ID_MIN,
              "physical restore before ownership return");
        check(scan[0] == 7 && scan[1] == 7 && draw[0] == 4 && draw[1] == 5 &&
              dirty_queue.count == 1 && palette[0].r == 11, "physical scan and draw restored separately");
        appslot_gfx_owner_exit(APP_ID_MIN);
        appslot_switch_to(APP_ID_SHELL);
        check(DISPLAY_V1_PRESENT_OK() && !gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &restored_sid) &&
              restored_sid != parent_sid && restored_sid != child_sid, "restored parent grant and new CLIENT sid");
        gfx_present_rect(0, 0, 1, 1);
        check(scan[0] == 4 && scan[1] == 7 && draw[1] == 5, "partial present preserves pending neighbor");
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
        check(!gfx2_display_leave(0), "duplicate leave uses stop evidence");
        check(!gfx_exit_stop(APP_ID_MIN, 5) && stop_calls == 2, "cached stop evidence");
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
        check(!start_display(0) && !enter_child(), "new handoff after provider recovery");
    } else if (CASE == 23 || CASE == 24 || CASE == 25) {
        check(!enter_child(), "small fullscreen acquisition");
        u32 sid;
        GFX2_SurfaceDesc desc;
        check(!gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &sid) &&
              !gfx2_surface_desc(sid, &desc), "live child CLIENT before restore failure");
        bind_fail = CASE == 23;
        grant_fail = CASE == 24;
        present_fail = CASE == 25;
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == OS32_ERR_IO,
              "bind, grant or present failure suppresses restored notification");
        check(!page_used && faults == 1, "restore failure releases page allocation");
        appslot_gfx_owner_exit(APP_ID_MIN);
        appslot_switch_to(APP_ID_SHELL);
        check(!DISPLAY_V1_PRESENT_OK(), "failed restore revokes grant");
        check(gfx2_surface_desc(sid, &desc) == OS32_ERR_STALE &&
              gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &sid) != 0,
              "failed restore unpublishes screen aliases");
    } else if (CASE == 32) {
        check(gfx_is_started() && enters == 1, "display active before reinitialization");
        rebind_fail = 1;
        check(start_display(0) == OS32_ERR_IO && !gfx_is_started() && enters == 1,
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
            check(gfx2_display_enter(0, &a, &gen) == OS32_ERR_BUSY && stop_calls == 1,
                  "new enter cannot consume old init's reservation");
        } else {
            check(!gfx2_display_enter(0, &a, &gen), "new enter consumes reservation");
            gfx_kapi_init();
            check(appslot_gfx_owner() == APP_ID_MIN && page_used && stop_calls == 1,
                  "old init cannot consume new enter's reservation");
        }
        check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1, "handoff exited");
    } else if (CASE == 27 || CASE == 28) {
        bind_fail = CASE == 27 ? 1 : 2;
        check(enter_child() == OS32_ERR_IO && !page_used, "failed child start releases snapshot");
        check(appslot_gfx_owner() == APP_ID_SHELL, "failed child start returns ownership");
        appslot_switch_to(APP_ID_SHELL);
        if (CASE == 27) {
#ifdef OBSERVE_PARENT
            check(unparks == 1, "cancelled start restores layers once");
#endif
            check(!faults && scan[0] == 7 && draw[0] == 4 && palette[0].r == 11 &&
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
