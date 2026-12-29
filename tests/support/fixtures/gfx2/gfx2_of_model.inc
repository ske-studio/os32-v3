/* Hardware, memory budget and console endpoints for the real display entry points. */
/* Use the byte-based PowerPC MMIO model on the i386 host. */
#define USB_TEST_SWAP 1
#include "sys/hal/gfx/gfx_core.c"
struct kdebug kdebug;
u8 kdebug_post_probe_armed;
#include "sys/kern/mm/pgalloc.h"
#include "sys/fs/fd_redirect.h"
#include "tests/support/fixtures/fm_control/check.h"
#include "tests/support/fixtures/fail.h"


#ifdef BIG_WIDTH
enum { W = BIG_WIDTH, H = W == 800 ? 600 : 1200, P = W+8, S = W+4, HEAP_BYTES = 192 * 1024 };
#else
enum { W = 644, H = 404, P = 652, S = 648, HEAP_BYTES = 1024 * 1024 };
#endif
static u8 draw[S * H] __attribute__((aligned(PAGE_SIZE)));
static unsigned heap_used, owner = APP_ID_SHELL;
static int gui = 1, cui;
static struct addrspace as;
static PaletteEntry palette[256];
unsigned input_test_irq;
u32 gfx_surface_unready;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
void display_flip_pages(int display, int access) { __builtin_trap(); }
const GfxBackendV2 gfx2_v1_shim = {0};
const GfxBackendV2 gfx2_lost_be = {0};
struct ledger_surface *ledger_surface_find(u32 backend, u32 role)
{
    for (u32 i = 0; i < 2; i++)
        if (ledger_surfaces[i].backend == backend && ledger_surfaces[i].role == role)
            return &ledger_surfaces[i];
    return NULL;
}
int ledger_surface_regen(u32 sid, const struct ledger_surface *s)
{
    return 1;
}
static unsigned lease_cancels;
int lease_cancel_surface(u32 sid) { ++lease_cancels; return 0; }
u32 paging_current_cr3(void) { return 0; }
u32 paging_kernel_pd_phys(void) { return 0; }
void paging_load_cr3(u32 p) {}
void fd_redirect_save(FdRedirectState *state) {}
void fd_redirect_restore(FdRedirectState *state) {}
void fd_redirect_clear_state(FdRedirectState *state) {}
void palette_shadow_reset(void) { kmemset(palette, 0, sizeof(palette)); }
const PaletteEntry *palette_get_all(void) { return palette; }
void palette_get(int idx, u8 *r, u8 *g, u8 *b)
{
    *r=palette[idx].r;
    *g=palette[idx].g;
    *b=palette[idx].b;
}
void palette_set(int idx, u8 r, u8 g, u8 b) { }
void palette_shadow_set(int idx, u8 r, u8 g, u8 b) { palette[idx] = (PaletteEntry){r, g, b}; }
void gfx_policy_reeval(void) {}
int con_sink_is_enabled(void) { return gui; }
int res_owner_get(void) { return owner; }
void res_owner_set(int id) { owner = id; }
int input_display_restore_lock(unsigned *flags) { *flags = 0; return 0; }
volatile int ring3_in_syscall, ring3_wm_depth;
int ring3_call_from_user(void) { return ring3_in_syscall && !ring3_wm_depth; }
int caller_access_get_user(struct caller_access *c) { c->app_id = owner; c->owner = owner; c->as = &as; return 1; }
void shell_print(const char *s, u8 attr) {  }
void kapi_sys_exit(int status) { check(0, "unexpected exit"); }
void gui_display_failed(void) {  }
void *kmalloc(u32 bytes)
{
    if (bytes > HEAP_BYTES - heap_used) return NULL;
    heap_used += bytes;
    static u8 heap[HEAP_BYTES];
    return heap + heap_used - bytes;
}
void *kzalloc(u32 bytes)
{
    void *p = kmalloc(bytes);
    if (p) kmemset(p, 0, bytes);
    return p;
}
void kfree(void *p)
{

}
u32 pgalloc_arena_end(void) { return 4096; }
u32 pgalloc_limit_pfn(void) { return ~0u; }
enum { SLOTS = 16, CAPACITY = 2 + 2 * S * H / PAGE_SIZE };
static u8 store[SLOTS][CAPACITY*PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static unsigned used[SLOTS], refuse_pages;
int pgalloc_alloc_n_owner(u32 who, int n, u32 first, u32 end, u32 flags, u32 *pfn)
{
    FAIL_IF(end != pgalloc_limit_pfn(), "surface end");
    if (refuse_pages && !--refuse_pages) return 0;
    for (unsigned i=0; i<SLOTS; i++) if (!used[i] && n>0 && n<=CAPACITY) {
        used[i]=n; *pfn=V2P(store[i])/PAGE_SIZE; return 1;
    }
    return 0;
}
int pgalloc_free_n_owner(u32 who, u32 pfn, int n)
{
    for (unsigned i=0; i<SLOTS; i++) if (P2V(pfn*PAGE_SIZE)==store[i] && used[i]==n) {
        used[i]=0; return 1;
    }
    __builtin_trap();
}
void gfx_policy_scan_changed(void) {}
int gfx_fullscreen_owner(void) { return appslot_gfx_owner() != APP_ID_SHELL; }
int paging_lease_unmap(struct addrspace *mapped, u32 base, u32 pages) { return 0; }
void pm_rh_text_open(u32 fb_va) {}
void pm_rh_text_putc(char ch) {}
int bootlog_is_active(void) { return 0; }
#include "sys/platform/powermac/console_text.c"
extern int bootjson_mode(const char *, unsigned, unsigned *, unsigned *, unsigned *, unsigned *);
int bootcfg_get(const char *key, char *out, unsigned cap)
{
    (void)key; (void)out; (void)cap;
    return 0;
}
void pointer_set_bounds(i16 x_min, i16 y_min, i16 x_max, i16 y_max)
{
    (void)x_min; (void)y_min; (void)x_max; (void)y_max;
}
#include "sys/dev/video/of_fb/backend_of_fb.h"

int pm_console_text_ready(void) { return cui; }
void pm_console_text_state(int present, int mapped, int font, u32 gen)
{
    cui = present && mapped && font;
}
#ifndef BIG_WIDTH
int gfx_console_open(u32 index, u32 head, struct gfx_console_target *out)
{
#if defined(TEST_OF_DAC) || defined(TEST_OF_SPLASH)
    *out = (struct gfx_console_target){.sid=1,.head=head,.generation=1};
    return 0;
#else
    __builtin_trap();
#endif
}
#endif
#if defined(TEST_OF_DAC) || defined(TEST_OF_SPLASH)
void unicode_file_load(void) {}
u32 unicode_file_debug_phys(void) { return 1; }
int kcg_file_load(const char *path) { return 0; }
const KcgModuleApi kcg_file_api = {0};
int pm_console_attach(struct gfx_console_target *t, const KcgModuleApi *api, unsigned top) { return 0; }
int con_backend_safe(void) { return 1; }
void pm_console_set_colors(const u8 ink[8], u8 bg) {}
void tvram_clear(void) {}
void console_hw_cursor_enable(void) {}
#endif
#ifndef BIG_WIDTH
int gfx_console_close(struct gfx_console_target *out) { return 0; }
#endif
int pm_console_retarget(struct gfx_console_target *target)
{
    return 0;
}
void pm_console_detach(void) {}
void kcg_file_unload(void) {}
void kprintf(u8 attr, const char *format, ...) {}
static struct pm_rh_colors boot_colors = {.rc=PM_RH_COLOR_OK};
const struct pm_rh_colors *pm_rh_full_colors(void)
{
    return &boot_colors;
}


static void setup_surfaces(unsigned bytes)
{
    ledger_surfaces[0] = (struct ledger_surface){
        .first=V2P(draw)/PAGE_SIZE,.npages=(bytes+PAGE_SIZE-1)/PAGE_SIZE,.planes=1,
        .format=GFX_FMT_PACKED8,.backing=LEDGER_SB_RAM,.backend=LEDGER_SF_OF_FB,
        .role=LEDGER_ROLE_CLIENT,.pitch=S,
        .width=W,.height=H,
    };
    ledger_surfaces[1] = ledger_surfaces[0];
    ledger_surfaces[1].role = LEDGER_ROLE_DISPLAY;
    ledger_surfaces[1].first = 1;
    ledger_surfaces[1].backing = LEDGER_SB_VRAM;
}

static void setup(unsigned bytes)
{
    setup_surfaces(bytes);
    appslot_gui_registration(1);
    u32 a, gen;
    u32 parent_mode = 0;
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
