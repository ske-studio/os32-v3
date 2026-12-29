/* Force-include the hardware boundary in every product translation unit. */
#ifndef GFX2_PC98_HOST_IO
#define GFX2_PC98_HOST_IO
#include "memmap.h"
#include "io.h"

void *pc98_host_window(u32 address);
u32 pc98_host_physical(const volatile void *p);
unsigned pc98_host_in(unsigned port);
void pc98_host_out(unsigned port, unsigned value);
__attribute__((noreturn)) void pc98_host_exit(int code);

#define P2V(pa) pc98_host_window(pa)
#define P2V_IO(pa) ((volatile void *)pc98_host_window(pa))
#define V2P(va) pc98_host_physical(va)

static inline int _irq_enabled(void) { return !input_test_irq; }
static inline unsigned inp(unsigned port) { return pc98_host_in(port); }
static inline void outp(unsigned port, unsigned value) { pc98_host_out(port, value); }
static inline void outpw(unsigned port, unsigned value) { pc98_host_exit(3); }
static inline void io_wait(void) { pc98_host_exit(3); }
#endif

/* The case includes the definitions once, in its own translation unit. */
#ifdef GFX2_PC98_DEFINE_BASE
#include "pc98.h"
#ifdef TRIDENT_HOST_DRAW
#include "sys/dev/video/trident/trident.h"
#endif
#ifdef PEGC_HOST_DRAW
#include "pegc.h"
#endif
#include "pc98_route.h"
#include "display_private.h"
#include "planar_native.h"
#include "gfx_internal.h"
#include "gfx_config.h"
#include "gfx.h"
#include "gfx_hal.h"
#include "gfx_sync.h"
#include "session.h"
#include "pgalloc.h"
#include "paging.h"
#include "appslot.h"
#include "display_provider.h"
#include "exec.h"
#include "exec_font_lease.h"
#include "exec_font_guard.h"
#include "fd_redirect.h"
#include "lease.h"
#include "ring3_str.h"
#include "system_surface.h"
#include "kstring.h"
#include "kdebug_resident_contract.h"
#include "sys/platform/pc98/video/splash_raster.h"

struct kdebug kdebug;
u8 kdebug_post_probe_armed;
unsigned input_test_irq;
u32 gfx_surface_unready;
static int owner = APP_ID_SHELL, gui;
static unsigned restore_calls, cursor_calls, display_failures, raster_calls;
static unsigned status_reads, dp, wp, dp_writes, wp_writes, dac_writes, dac_index;
static struct { u16 port; u8 value; } outputs[4096];
static unsigned output_count;
static int scroll_pending, scroll_low_seen, scroll_retrace_seen;
static u8 red_at_flip;
static const u8 (*flip_image)[GVRAM_PLANE_SIZE];
static unsigned flip_bytes, flip_samples, flip_errors, expected_flip_dp, expected_flip_wp;
static u8 dac[256][3];
static const u32 plane_address[] = {VRAM_PLANE_B, VRAM_PLANE_R, VRAM_PLANE_G, VRAM_PLANE_I};
static u8 banks[2][GVRAM_PLANES][GVRAM_PLANE_SIZE];
static u16 text_chars[TVRAM_COLS * TVRAM_ROWS], text_attrs[TVRAM_COLS * TVRAM_ROWS];
#ifdef GF_ROUTE_TEST
static u8 gf_client[640 * 480] __attribute__((aligned(PAGE_SIZE)));
static u8 gf_bar1[2 * 1024 * 1024] __attribute__((aligned(PAGE_SIZE)));
static u32 gf_bar0[0x10020c / 4 + 1];
static unsigned route_step, stop_step, port_step, restore_step, cell_step, cell_end_step, cursor_step;
#endif
#ifdef PEGC_HOST_DRAW
static u8 client[PEGC_PITCH * PEGC_HEIGHT_480] __attribute__((aligned(PAGE_SIZE)));
#else
static u8 client[MEM_GFX_BB_SIZE] __attribute__((aligned(PAGE_SIZE)));
#endif
/* D1 §5, per run: B uses 63+32+63 pages; R peaks at 63+95 (parent image)+63+32+63. */
#if defined(TRIDENT_HOST_DRAW) || defined(GF_ROUTE_TEST)
static u8 pages[32 * 1024 * 1024] __attribute__((aligned(PAGE_SIZE)));
#else
/* Packed parent, child and restored parent each allocate a base. */
static u8 pages[(316 + 3 * 75) * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
#endif
static unsigned next_page, page_allocs, fail_page_alloc, page_frees;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];

void pc98_host_exit(int code)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(code) : "memory");
    __builtin_unreachable();
}

static unsigned route_value, route_stuck, cell_fault, cell_accesses;
static int route_call_active;
static u16 route_cell, failed_cell;

unsigned pc98_host_in(unsigned port)
{
    if (port == PC98_ROUTE_PORT && route_call_active) return route_value;
    if (port != GDC_GFX_STAT && port != GDC_TEXT_STAT) pc98_host_exit(3);
    unsigned status = (++status_reads & 1) ? GDC_STAT_VSYNC : 0;
    if (port == GDC_GFX_STAT && scroll_pending) {
        if (!status) scroll_low_seen = 1;
        else if (scroll_low_seen) scroll_retrace_seen = 1;
    }
    return status;
}

void pc98_host_out(unsigned port, unsigned value)
{
    if (output_count == sizeof(outputs) / sizeof(outputs[0])) pc98_host_exit(3);
    outputs[output_count].port = port;
    outputs[output_count++].value = value;
    switch (port) {
    case PC98_ROUTE_PORT:
        if (!route_call_active) pc98_host_exit(3);
#ifdef GF_ROUTE_TEST
        if (value == PC98_ROUTE_98) port_step = ++route_step;
#endif
        if (!route_stuck) route_value = value;
        break;
    case MODE_FF1_PORT:
    case MODE_FF2_PORT: break;
    case GDC_GFX_CMD:
        scroll_pending = value == GDC_CMD_SCROLL;
        if (scroll_pending) scroll_low_seen = scroll_retrace_seen = 0;
        break;
    case GDC_GFX_PARAM: scroll_pending = 0; break;
    case GDC_DISP_PAGE:
        dp = value;
        if (flip_image) {
            ++flip_samples;
            if (dp != expected_flip_dp || wp != expected_flip_wp) {
                ++flip_errors;
            } else {
                for (unsigned p = 0; p < GVRAM_PLANES; ++p)
                    if (memcmp(banks[dp][p], flip_image[p], flip_bytes)) ++flip_errors;
            }
        }
        if (dp) red_at_flip = dac[2][0];
        ++dp_writes;
        break;
    case GDC_ACCESS_PAGE: wp = value; ++wp_writes; break;
    case PAL_IDX_PORT: dac_index = (u8)value; ++dac_writes; break;
    case PAL_R_PORT: dac[dac_index][0] = value; ++dac_writes; break;
    case PAL_G_PORT: dac[dac_index][1] = value; ++dac_writes; break;
    case PAL_B_PORT: dac[dac_index][2] = value; ++dac_writes; break;
    default: pc98_host_exit(3);
    }
}

static struct addrspace spaces[APP_SLOT_COUNT];
static u8 user_ok[2 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static u8 user_bad[PAGE_SIZE];
static unsigned copies;
volatile int ring3_in_syscall, ring3_wm_depth;

int ring3_call_from_user(void)
{
    return ring3_guard_active(ring3_in_syscall, ring3_wm_depth);
}

int caller_access_get_user(struct caller_access *out)
{
    struct addrspace *as = &spaces[owner];
    *out = (struct caller_access){CALLER_USER, owner, as, paging_current_cr3(),
                                  as->owner, as->generation};
    return 1;
}

int caller_access_get(struct caller_access *out)
{
    if (ring3_wm_depth) {
        *out = (struct caller_access){CALLER_TRUSTED, appslot_cur(), 0,
                                      paging_kernel_pd_phys(), res_owner_get(), 0};
        return 1;
    }
    return ring3_in_syscall && caller_access_get_user(out);
}

static int allowed(u32 p, u32 len)
{
    return len <= sizeof(user_ok) && p - (u32)user_ok <= sizeof(user_ok) - len;
}

int ring3_user_range_ok(u32 p, u32 len)
{
    return !ring3_call_from_user() || (p && (!len || allowed(p, len)));
}

int ring3_user_range_writable(u32 p, u32 len)
{
    return !ring3_call_from_user() || !len || allowed(p, len);
}

static int caller_range(const struct caller_access *c, const void *p, u32 len)
{
    if (!len) return 1;
    if (c->origin == CALLER_USER)
        return c->app_id == owner && c->as == &spaces[owner] &&
               c->owner == spaces[owner].owner && allowed((u32)p, len);
    return c->origin == CALLER_TRUSTED && c->app_id == APP_ID_SHELL && !c->as &&
           c->pd_phys == paging_kernel_pd_phys() && c->owner == LEDGER_OWNER_GSHELL &&
           !c->generation && p;
}
int check_caller_write_range(const struct caller_access *c, void *dst, u32 len)
{
    return caller_range(c, dst, len);
}
int copy_to_caller(const struct caller_access *c, void *dst, const void *src, u32 len)
{
    if (!caller_range(c, dst, len)) return 0;
    kmemcpy(dst, src, len);
    ++copies;
    return 1;
}
int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{
    __builtin_trap();
}

int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 len)
{
    if (!caller_range(c, src, len)) return 0;
    kmemcpy(dst, src, len);
    ++copies;
    return 1;
}

u32 display_provider_display_records(u32 backend)
{
    return backend == LEDGER_SF_PC98 ? GVRAM_PLANES : 1;
}
u32 display_provider_display_first(u32 plane) { return plane_address[plane] / PAGE_SIZE; }

#ifdef GFX2_PC98_LEASE
static u32 pd[PTE_COUNT] __attribute__((aligned(PAGE_SIZE)));
static u32 pt[2][PTE_COUNT] __attribute__((aligned(PAGE_SIZE)));
static unsigned maps;
volatile u32 kctx_irq_depth, kctx_exc_depth;
u32 paging_kernel_pd_phys(void) { return (u32)pd; }
int paging_lease_root_context(const struct addrspace *as) { return as == &spaces[owner]; }
int ledger_surface_validate(const struct ledger_surface *s) { return s->npages != 0; }
int ledger_surface_release(u32 sid) { pc98_host_exit(3); }
int system_surface_source(u32 role, struct surface_query_source *out) { pc98_host_exit(3); }

int paging_lease_map(struct addrspace *as, const struct lease_mapping *m, u32 n)
{
    for (u32 i = 0; i < n; ++i) {
        as->leases[m[i].slot] = (struct as_lease){m[i].token, m[i].sid, m[i].generation,
                                                 m[i].base, m[i].npages, m[i].flags};
        ++ledger_surfaces[m[i].sid].lease_count;
    }
    maps += n;
    return 0;
}
#else
u32 paging_kernel_pd_phys(void) { return 0; }
int lease_cancel_surface(u32 sid) { return 0; }
#endif

static int model_ram(u32 address)
{
#ifdef GFX2_PC98_LEASE
    if (address - (u32)pd < sizeof(pd) || address - (u32)pt < sizeof(pt)) return 1;
#endif
#ifdef GF_ROUTE_TEST
    if (address - (u32)gf_client < sizeof(gf_client) ||
        address - (u32)gf_bar1 < sizeof(gf_bar1) || address == (u32)gf_bar0) return 1;
#endif
    return address - (u32)client < sizeof(client) || address - (u32)pages < sizeof(pages);
}

void *pc98_host_window(u32 address)
{
#ifdef PEGC_HOST_DRAW
    extern void *pegc_host_window(u32 base);
    if (address == PEGC_LINEAR_BASE || address == PEGC_LINEAR_ALT_BASE)
        return pegc_host_window(address);
#endif
#ifdef TRIDENT_HOST_DRAW
    extern u8 trident_aperture[];
    if (address == TRI_BAR0_PHYS) return trident_aperture;
#endif
    for (unsigned i = 0; i < GVRAM_PLANES; ++i)
        if (address == plane_address[i]) return banks[wp & 1][i];
    if (address == DISPLAY_RECOVER_CELL && route_call_active) {
#ifdef GF_ROUTE_TEST
        cell_end_step = ++route_step;
        if (!cell_step) cell_step = cell_end_step;
#endif
        ++cell_accesses;
        return cell_fault && cell_accesses == 3 ? &failed_cell : &route_cell;
    }
    if (address == TVRAM_CHAR_BASE) return text_chars;
    if (address == TVRAM_ATTR_BASE) return text_attrs;
    if (model_ram(address)) return (void *)address;
    pc98_host_exit(3);
}

u32 pc98_host_physical(const volatile void *p)
{
    if (model_ram((u32)p)) return (u32)p;
    if (p == text_chars) return TVRAM_CHAR_BASE;
    if (p == text_attrs) return TVRAM_ATTR_BASE;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < GVRAM_PLANES; ++i)
            if (p == banks[bank][i]) return plane_address[i];
    pc98_host_exit(3);
}

static void pc98_base_init(void)
{
    for (int id = APP_ID_SHELL; id <= APP_ID_MAX; ++id) {
        spaces[id].owner = id == APP_ID_SHELL ? LEDGER_OWNER_GSHELL : LEDGER_OWNER_FIXED_LAST + id;
        spaces[id].generation = 1;
        spaces[id].pd_phys = paging_kernel_pd_phys();
    }
#ifdef GFX2_PC98_LEASE
    for (unsigned off = 0; off < sizeof(client); off += PAGE_SIZE) {
        u32 va = (u32)client + off;
        u32 *table = pt[(va >> 22) - ((u32)client >> 22)];
        pd[va >> 22] = (u32)table | PTE_PRESENT;
        table[(va / PAGE_SIZE) % PTE_COUNT] = va | PTE_PRESENT;
    }
#endif
    ledger_surfaces[0] = (struct ledger_surface){
        .first = V2P(client) / PAGE_SIZE, .npages = sizeof(client) / PAGE_SIZE,
        .gen = 1, .width = GFX_WIDTH, .height = GFX_HEIGHT, .pitch = GFX_BPL,
        .owner = LEDGER_OWNER_BOOT, .backing = LEDGER_SB_RAM, .backend = LEDGER_SF_PC98,
        .role = LEDGER_ROLE_CLIENT, .format = GFX_BB_PLANAR4, .planes = GVRAM_PLANES,
        .cache = LEDGER_CACHE_WB, .perm_max = LEDGER_PERM_RW,
        .plane_offset = {0, GFX_PLANE_SZ, 2 * GFX_PLANE_SZ, 3 * GFX_PLANE_SZ}
    };
    for (unsigned i = 0; i < GVRAM_PLANES; ++i)
        ledger_surfaces[i + 1] = (struct ledger_surface){
            .first = plane_address[i] / PAGE_SIZE, .npages = GVRAM_PLANE_SIZE / PAGE_SIZE,
            .gen = 1, .width = GFX_WIDTH, .height = GFX_HEIGHT, .pitch = GFX_BPL,
            .owner = LEDGER_OWNER_KERNEL, .backing = LEDGER_SB_VRAM, .backend = LEDGER_SF_PC98,
            .role = LEDGER_ROLE_DISPLAY, .format = GFX_BB_PLANAR4, .planes = 1,
            .cache = LEDGER_CACHE_UC, .perm_max = LEDGER_PERM_RW
        };
    gfx_set_backend_pref(LEDGER_SF_PC98);
}

#ifndef TRIDENT_HOST_DRAW
struct ledger_surface *ledger_surface_find(u32 backend, u32 role)
{
    for (unsigned i = 0; i < LEDGER_MAX_SURFACES; ++i) {
        struct ledger_surface *sf = &ledger_surfaces[i];
        if (sf->npages && sf->backend == backend && sf->role == role) return sf;
    }
    return 0;
}

int ledger_surface_regen(u32 sid, const struct ledger_surface *geom)
{
    struct ledger_surface *sf = &ledger_surfaces[sid];
    if (!sf->npages || sf->lease_count || sf->closing) return 0;
    ++sf->gen;
    return 1;
}

#endif

int ledger_owner_new(u32 kind, u32 id, const char *name, u32 *out)
{
    *out = LEDGER_OWNER_FIXED_LAST + 1;
    return 1;
}

int pgalloc_alloc_n_owner(u32 who, int n, u32 first, u32 end, u32 flags, u32 *pfn)
{
    if (++page_allocs == fail_page_alloc || n <= 0 ||
        (unsigned)n > sizeof(pages) / PAGE_SIZE - next_page) return 0;
    *pfn = V2P(pages) / PAGE_SIZE + next_page;
    next_page += n;
    return 1;
}

int pgalloc_free_n_owner(u32 who, u32 pfn, int n) { ++page_frees; return 1; }
int pgalloc_page_owned(u32 pfn, u32 owner) { __builtin_trap(); }
u32 pgalloc_limit_pfn(void) { return ~0u; }
u32 paging_current_cr3(void) { return paging_kernel_pd_phys(); }
void paging_load_cr3(u32 cr3) {}
int paging_lease_unmap(struct addrspace *as, u32 base, u32 npages) { return 0; }

#ifdef GF_ROUTE_TEST
enum { HEAP_SLOTS = 9 }; /* Two bound heads and a temporary READBACK tile. */
#else
enum { HEAP_SLOTS = 8 };
#endif
static u8 heap[HEAP_SLOTS][MEM_GFX_BB_SIZE] __attribute__((aligned(16)));
static unsigned heap_used[HEAP_SLOTS], heap_allocs, fail_heap_alloc, heap_frees;

void *kmalloc(u32 bytes)
{
    if (++heap_allocs == fail_heap_alloc || bytes > sizeof(heap[0])) return 0;
    for (unsigned i = 0; i < sizeof(heap_used) / sizeof(heap_used[0]); ++i)
        if (!heap_used[i]) {
            heap_used[i] = 1;
            return heap[i];
        }
    return 0;
}

void *kzalloc(u32 bytes)
{
    void *p = kmalloc(bytes);
    if (p) kmemset(p, 0, bytes);
    return p;
}

void kfree(void *p)
{
    if (!p) return;
    for (unsigned i = 0; i < sizeof(heap_used) / sizeof(heap_used[0]); ++i)
        if (heap[i] == p && heap_used[i]) {
            heap_used[i] = 0;
            ++heap_frees;
            return;
        }
    pc98_host_exit(3);
}

int res_owner_get(void) { return owner; }
void res_owner_set(int id) { owner = id; }
int con_sink_is_enabled(void) { return gui; }
int input_display_restore_lock(unsigned *flags) { *flags = irq_save(); return 0; }
void gui_display_failed(void) { ++display_failures; }
int kcg_module_ready(void) { return 1; }
void kprintf(u8 attr, const char *format, ...) {}
void __wrap_display_restore_98(void) {
#ifdef GF_ROUTE_TEST
    restore_step = ++route_step;
#endif
    ++restore_calls;
}
void con_backend_cursor_shape(int visible) {}
void console_hw_cursor_enable(void) {
#ifdef GF_ROUTE_TEST
    cursor_step = ++route_step;
#endif
    ++cursor_calls;
}
void pc98_splash_raster_reset(void) {}
struct SplashRaster *pc98_splash_raster_state(void)
{
    static struct SplashRaster state;
    ++raster_calls;
    return &state;
}
int pc98_splash_raster_table(struct SplashRaster *s, const GFX_RasterPalTable *t)
{
    ++raster_calls;
    return 0;
}

void shell_print(const char *s, u8 attr) { pc98_host_exit(3); }
void kapi_sys_exit(int status) { pc98_host_exit(3); }
#ifdef TRI_REALLOC_FAIL
int gfx_return_emergency(u32 who, int reason) { return 0; }
#else
int gfx_return_emergency(u32 who, int reason) { pc98_host_exit(3); }
#endif
#if !defined(PEGC_HOST_DRAW) && !defined(TRIDENT_HOST_DRAW)
int gfxsync_flush(GfxSyncCtx *ctx) { pc98_host_exit(3); }
int gfxsync_mode(const GfxSyncCtx *ctx) { pc98_host_exit(3); }
#endif
i32 font_lease_shell_open(const char *p, u32 gen, u32 *id, u32 *size) { pc98_host_exit(3); }
i32 font_lease_shell_read_at(u32 id, u32 gen, u32 off, void *dst, u32 size) { pc98_host_exit(3); }
i32 font_lease_shell_validate(u32 id, u32 gen) { pc98_host_exit(3); }
i32 font_lease_shell_close(u32 id, u32 gen) { pc98_host_exit(3); }
void boot_settled(void) { __builtin_trap(); }
int boot_rescue(void) { __builtin_trap(); }
int font_guard_run(int (*fn)(void *), void *ctx) { pc98_host_exit(3); }
#if !defined(PEGC_HOST_DRAW) && !defined(TRIDENT_HOST_DRAW)
int gfxsync_read_rows(GfxSyncCtx *c, u32 x, u32 y, u32 w, u32 h, u8 *p, u32 pitch)
{ pc98_host_exit(3); }
int gfxsync_write_rows(GfxSyncCtx *c, u32 x, u32 y, u32 w, u32 h, const u8 *p, u32 pitch)
{ pc98_host_exit(3); }
void gfxsync_profile(const GfxSyncCtx *c, char out[16]) { pc98_host_exit(3); }
#endif
u32 paging_pte_flags(u32 va) { pc98_host_exit(3); }
#endif
