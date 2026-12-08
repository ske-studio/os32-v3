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
#include "gfx_config.h"
#include "gfx.h"
#include "gfx_hal.h"
#include "gfx_sync.h"
#include "session.h"
#include "pgalloc.h"
#include "paging.h"
#include "app_ids.h"
#include "kstring.h"
#include "sys/platform/pc98/video/splash_raster.h"

unsigned input_test_irq;
u32 gfx_surface_unready;
static int owner = APP_ID_SHELL, gui;
static unsigned restore_calls, cursor_calls, display_failures, raster_calls;
static unsigned status_reads, dp, wp, dp_writes, wp_writes, dac_writes, dac_index;
static struct { u16 port; u8 value; } outputs[4096];
static unsigned output_count;
static int scroll_pending, scroll_low_seen, scroll_retrace_seen;
static u8 dac[256][3];
static const u32 plane_address[] = {VRAM_PLANE_B, VRAM_PLANE_R, VRAM_PLANE_G, VRAM_PLANE_I};
static u8 banks[2][GVRAM_PLANES][GVRAM_PLANE_SIZE];
static u16 text_chars[TVRAM_COLS * TVRAM_ROWS], text_attrs[TVRAM_COLS * TVRAM_ROWS];
static u8 client[MEM_GFX_BB_SIZE] __attribute__((aligned(PAGE_SIZE)));
/* D1 §5, per run: B uses 63+32+63 pages; R peaks at 63+95 (parent image)+63+32+63. */
static u8 pages[316 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static unsigned next_page, page_allocs, fail_page_alloc, page_frees;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];

void pc98_host_exit(int code)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(code) : "memory");
    __builtin_unreachable();
}

unsigned pc98_host_in(unsigned port)
{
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
    case MODE_FF1_PORT:
    case MODE_FF2_PORT: break;
    case GDC_GFX_CMD:
        scroll_pending = value == GDC_CMD_SCROLL;
        if (scroll_pending) scroll_low_seen = scroll_retrace_seen = 0;
        break;
    case GDC_GFX_PARAM: scroll_pending = 0; break;
    case GDC_DISP_PAGE: dp = value; ++dp_writes; break;
    case GDC_ACCESS_PAGE: wp = value; ++wp_writes; break;
    case PAL_IDX_PORT: dac_index = (u8)value; ++dac_writes; break;
    case PAL_R_PORT: dac[dac_index][0] = value; ++dac_writes; break;
    case PAL_G_PORT: dac[dac_index][1] = value; ++dac_writes; break;
    case PAL_B_PORT: dac[dac_index][2] = value; ++dac_writes; break;
    default: pc98_host_exit(3);
    }
}

static int model_ram(u32 address)
{
    return address - (u32)client < sizeof(client) || address - (u32)pages < sizeof(pages);
}

void *pc98_host_window(u32 address)
{
    for (unsigned i = 0; i < GVRAM_PLANES; ++i)
        if (address == plane_address[i]) return banks[wp & 1][i];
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
    gfx_set_backend_pref(GFX_PREF_PC98);
}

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
u32 pgalloc_arena_end(void) { return ~0u; }
u32 paging_current_cr3(void) { return 0; }
u32 paging_kernel_pd_phys(void) { return 0; }
void paging_load_cr3(u32 cr3) {}
int paging_lease_unmap(struct addrspace *as, u32 base, u32 npages) { return 0; }
int lease_cancel_surface(u32 sid) { return 0; }

static u8 heap[4][MEM_GFX_BB_SIZE] __attribute__((aligned(16)));
static unsigned heap_used[4], heap_allocs, fail_heap_alloc, heap_frees;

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
void __wrap_display_restore_98(void) { ++restore_calls; }
void console_hw_cursor_enable(void) { ++cursor_calls; }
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
int gfx_return_emergency(u32 who, int reason) { pc98_host_exit(3); }
int gfxsync_flush(GfxSyncCtx *ctx) { pc98_host_exit(3); }
int gfxsync_mode(const GfxSyncCtx *ctx) { pc98_host_exit(3); }
#endif
