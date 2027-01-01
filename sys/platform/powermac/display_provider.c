#include "sys/kern/mm/pgalloc.h"
#include "display_provider.h"
#include "sys/dev/video/rage128/rage128_module.h"
#include "device_reservation.h"
#include "gfx_lifecycle.h"
#include "kcg_contract.h"
#include "sys/kern/gfx/osri/gfx_osri_view.h"
#include "display_restore.h"
#include "gfx_present_contract.h"
#include "sys/kern/exec/appslot.h"
#include "sys/dev/video/of_fb/backend_of_fb.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "rh_observe.h"
#include "kselftest.h"
#include "sys/arch/ppc/kernel_boot.h"
#include "physmem.h"
#include "paging.h"
#include "kstring.h"
#include "arch_io.h"
#include <stdint.h>
#include "kprintf.h"
#include "pm_console.h"
#include "platform_gf.h"
#include "geforce_contract.h"
#include "geforce_module.h"
#include "geforce_provider.inc"
#include "sys/kern/init/sysconfig.h"
#include "config.h"
#include "sys/fs/vfs.h"

int pm_gfx_oneshot(const char *tag)
{
    char value[SYS_CFG_ARG_BYTES];
    if (bootcfg_update("GFX", "of_fb", 0) || vfs_sync() ||
        bootcfg_get("GFX", value, sizeof(value)) != 1 || kstrcmp(value, "of_fb")) {
        kprintf(KLOG_ATTR, "[%s] one-shot write failed, not loading\n", tag);
        return -1;
    }
    return 0;
}

struct r128_scan_view pm_scan_view;
static int reserved_kind;
static GfxSyncCtx *rage_sync[2];

static GfxSyncCtx *of_fb_sync[2];

static int session_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    GfxBackend *be = provider;
    return be->v2->palette(be->v2->ctx, first, count, rgb);
}

int display_provider_set_palette(GfxBackend *be, int first, int count, const u8 *rgb)
{
    (void)be;
    if (g_backend != &gfx_backend_of_fb) {
        if (!display_provider_present_ok()) return OS32_ERR_BUSY;
        return gfx2_palette_update_v1(gfx2_active(), first, count, rgb);
    }
    return of_fb_palette(first, count, rgb);
}

int display_provider_restore_palette(GfxBackend *be, int first, int count, const u8 *rgb)
{
    (void)be;
    if (g_backend != &gfx_backend_of_fb)
        return gfx2_palette_update_v1(gfx2_active(), first, count, rgb);
    return of_fb_restore_palette(first, count, rgb);
}

static struct of_fb_desc saved;

static u32 of_fb_key(void)
{
    return saved.display || of_fb_ready() ? LEDGER_OWNER_GFX : 0;
}

int pm_rage128_load(void) __attribute__((weak));

static const struct gfx_provider providers[] = {
    { .v1 = &gfx_backend_rage128, .kind = LEDGER_SF_RAGE128, .load = pm_rage128_load,
      .driver = "rage128", .auto_probe = true,
      .client_before_init = true, .scan_pool = GFX2_POOL_VRAM, .leave_on_switch = true,
      .bundle_role = LEDGER_ROLE_CLIENT, .connector_type = GFX2_CONN_VGA,
      .overlay_fmt = 0x1e, .overlay_filter = 0x0e, /* YUY2 through YV12, all filters */
      .sync = rage_sync, .apply_palette = session_palette },
    GEFORCE_PROVIDER_ROW(pm_geforce_load),
    { .leave_on_switch = true, .v1 = DISPLAY_FALLBACK_BACKEND, .kind = LEDGER_SF_OF_FB, .sync = of_fb_sync,
      .bundle_role = LEDGER_ROLE_CLIENT, .client_before_init = true, .key = of_fb_key,
      .scan_pool = GFX2_POOL_SYSMEM, .driver = "of_fb", .connector_type = GFX2_CONN_VGA, .apply_palette = session_palette }
};
const struct gfx_provider *const display_table = providers;
const u32 display_table_count = sizeof(providers) / sizeof(providers[0]);

static GfxSyncCtx *sync_ctx;

/* QEMU standard VGA BAR2. Byte order follows NetBSD mach64_putpalreg.
 * Keep the mask programmed by OF. DISPI enable bit 5 selects 8-bit DAC. */
static u8 dac_shift;
static void std_vga_write(void *ctx, u8 index, u8 r, u8 g, u8 b)
{
    u32 base = (u32)(uintptr_t)ctx;
    ppc_store8(base + 0x408, index);
    ppc_store8(base + 0x409, r >> dac_shift);
    ppc_store8(base + 0x409, g >> dac_shift);
    ppc_store8(base + 0x409, b >> dac_shift);
}

static void prepare(void)
{
    if (!of_fb_ready() && saved.display) (void)of_fb_bind(&saved);
}
void display_provider_post_init(void)
{
    display_text_hide();
    struct gfx2_adapter *a = gfx2_active();
    if (a) gfx2_head_detach(a, 0);
}
static void enter(void)
{
    if (of_fb_ready() && gfx_is_started()) of_fb_enter_frame();
}
static void leave(void) { of_fb_leave_palette(); }
static void shutdown(void)
{
    struct gfx2_adapter *a = gfx2_active();
    /* Unbinding invalidates targets and submissions from this OF session. */
    if (of_fb_ready() && a && a->kind == LEDGER_SF_OF_FB) a->gen++;
    (void)gfx2_sync_publish(LEDGER_SF_OF_FB, 0, 0);
    gfxsync_unbind(sync_ctx);
    sync_ctx = 0;
    of_fb_unbind();
}
static void init(void)
{
    prepare();
    /* The v1 aliases must always name RAM. The OF backend alone transfers to
     * the device, with native-endian aligned stores; generic sync writes never
     * target this device (their byte/LE transfer policy is not suitable). */
    GfxSyncTarget t = {.va = saved.shadow, .bytes = saved.shadow_bytes,
                       .pitch = saved.shadow_pitch, .fmt = GFX2_FMT_INDEX8};
    if (!of_fb_ready()) return;
    if (!sync_ctx && gfxsync_bind("of_fb", &t, &sync_ctx)) { of_fb_unbind(); return; }
    (void)gfx2_sync_publish(LEDGER_SF_OF_FB, 0, sync_ctx);
}
int display_provider_builtin_pref(void)
{
    return reserved_kind ? reserved_kind : -1;
}
void display_provider_boot_reserve(int pref, void (*bind_client)(void))
{
    const struct pm_rh_fb *fb = pm_rh_full_framebuffer();
    const struct ppc_boot_devices *dev = ppc_boot_devices();
    struct ledger_surface sf = {0};
    u32 pfn, rid, bytes, pages, offset;
    (void)pref;
    if (reserved_kind || !fb || !dev || dev->fb_full_rc != PM_RH_FULL_OK ||
        !dev->fb_va || fb->depth != 8 ||
        (pm_rh_full_colors()->rc != PM_RH_COLOR_OK &&
         pm_rh_full_colors()->rc != PM_RH_COLOR_WRITTEN) || !fb->width || (fb->width & 3) ||
        fb->width > 65535 || !fb->height || fb->height > 65535 ||
        fb->stride < fb->width || fb->stride > 65535 || (fb->stride & 3) ||
        (dev->fb_va & 3) || (fb->pa & 3) ||
        (dev->fb_va & (PAGE_SIZE - 1)) != (fb->pa & (PAGE_SIZE - 1)) ||
        fb->height > PM_RH_FB_FULL_LIMIT / fb->stride) return;
    bytes = fb->stride * fb->height;
    offset = fb->pa & (PAGE_SIZE - 1);
    if (bytes > fb->bytes || offset > PM_RH_FB_FULL_LIMIT - bytes) return;
    u32 window = pm_rage128_window ? pm_rage128_window() : 0;
    u32 kind = window ? LEDGER_SF_RAGE128 : LEDGER_SF_OF_FB;
    u32 pitch = window ? fb->width : fb->stride;
    u32 first = (window ? window : fb->pa) / PAGE_SIZE;
    if (window) {
        offset = 0;
        bytes = pitch * fb->height;
    }
    pages = (offset + bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    u32 display_pages = window ? R128_WINDOW_BYTES / PAGE_SIZE : pages;
    struct ledger_resource r = {.decode_first = first,
        .decode_end = first + display_pages, .bus = LEDGER_BUS_FIXED,
        .width_basis = LEDGER_WB_GLUE_CONST};
    u32 owner, sid;
    if (ledger_device_commit(DEVRES_GROUP_FIXED, &r, 1, &owner, &rid) ||
        !ledger_resource_set_map(rid, r.decode_first, r.decode_end)) return;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, (int)pages,
            MEM_POOL_BASE / PAGE_SIZE, pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &pfn)) return;
    kmemset(P2V(pfn * PAGE_SIZE), 0, pages * PAGE_SIZE);
    sf = (struct ledger_surface){.first = pfn, .npages = pages,
        .width = fb->width, .height = fb->height, .pitch = pitch,
        .owner = LEDGER_OWNER_BOOT, .backing = LEDGER_SB_RAM,
        .backend = kind, .role = LEDGER_ROLE_CLIENT,
        .format = GFX_BB_PACKED8, .planes = 1, .cache = LEDGER_CACHE_WB,
        .perm_max = LEDGER_PERM_RW};
    if (!ledger_surface_create(&sf, &sid)) {
        (void)pgalloc_free_n_owner(LEDGER_OWNER_BOOT, pfn, (int)pages);
        return;
    }
    sf.npages = display_pages;
    sf.first = r.decode_first; sf.owner = LEDGER_OWNER_GFX;
    sf.plane_offset[0] = offset;
    sf.backing = LEDGER_SB_MMIO; sf.role = LEDGER_ROLE_DISPLAY;
    sf.cache = LEDGER_CACHE_UC; sf.perm_max = LEDGER_PERM_NONE;
    if (!ledger_surface_create(&sf, 0)) {
        (void)ledger_surface_release(sid);
        return;
    }
    bind_client();
    reserved_kind = kind;
    if (pm_geforce_loaded() && !geforce_boot_reserve()) {
        kprintf(KLOG_ATTR, "[gfx] geforce boot_reserve failed\n");
        gfx_set_backend_pref(LEDGER_SF_OF_FB);
    }
    if (window) {
        display_provider_set_fallback(&gfx_backend_rage128);
        kprintf(KLOG_ATTR, "[rage128] takeover window=%08x shadow=%u\n", window, bytes);
        GfxSyncTarget t = {.va = P2V(pfn * PAGE_SIZE), .bytes = pages * PAGE_SIZE,
                           .pitch = pitch, .fmt = GFX2_FMT_INDEX8};
        if (!gfxsync_bind("rage128", &t, &sync_ctx))
            (void)gfx2_sync_publish(kind, 0, sync_ctx);
        return;
    }
    pm_scan_view = (struct r128_scan_view){.va = (volatile u8 *)dev->fb_va,
        .width = fb->width, .height = fb->height, .stride = pitch, .pixel_bytes = 1};
    const u32 top = PM_RH_TOP;
    saved = (struct of_fb_desc){.display = (volatile u8 *)dev->fb_va,
        .clut = pm_rh_full_colors()->clut, .palette_allowed = display_provider_present_ok,
        .shadow = P2V(pfn * PAGE_SIZE), .width = fb->width, .height = fb->height,
        .pitch = fb->stride, .bytes = bytes, .shadow_pitch = fb->stride,
        .shadow_bytes = pages * PAGE_SIZE, .protected_rows = fb->height < top ? fb->height : top};
    gfx_backend_of_fb.prepare = prepare;
    gfx_backend_of_fb.init = init;
    gfx_backend_of_fb.enter = enter;
    gfx_backend_of_fb.leave = leave;
    gfx_backend_of_fb.shutdown = shutdown;
    if (!of_fb_bind(&saved) && dev->dac_va && saved.clut) {
        dac_shift = ppc_load8(dev->dac_va + 0x508) & 0x20 ? 0 : 2;
        if (!of_fb_register_palette(std_vga_write, (void *)dev->dac_va)) {
            saved.write_color = std_vga_write;
            saved.palette_ctx = (void *)dev->dac_va;
        }
    }
}
u32 display_provider_display_records(u32 backend) { (void)backend; return 1; }
u32 display_provider_display_first(u32 plane)
{
    struct ledger_surface *s = ledger_surface_find(reserved_kind, LEDGER_ROLE_DISPLAY);
    return !plane && s ? s->first : 0;
}
int display_provider_init_failed(GfxBackend *b)
{
    if (b == &gfx_backend_geforce) {
        gfx_set_backend_pref(LEDGER_SF_OF_FB);
        kprintf(KLOG_ATTR, "[gfx] backend=geforce init failed -> of_fb\n");
        return 0;
    }
    b->shutdown();
    return -1;
}
int display_provider_idle_safe(int pref) { (void)pref; return 0; }
/* App IDs start at one. Only a successful public init grants permission. */
static int present_owner;
static u32 present_generation;

int display_provider_public_init_ok(int owner)
{
    struct gfx2_adapter *a = gfx2_active();
    if (!a || a->v1 != g_backend || a->state != GFX2_AD_OK || !a->v1->probe())
        return OS32_ERR_IO;
    present_generation = a->gen;
    present_owner = owner;
    return 0;
}

int display_provider_present_ok(void)
{
    struct gfx2_adapter *a = gfx2_active();
    /* Palette and scroll share this present gate. */
    return appslot_gui_present_ok() && present_owner && present_owner == appslot_present_owner() &&
           a && a->v1 == g_backend && a->state == GFX2_AD_OK &&
           a->v1->probe() && present_generation == a->gen;
}

int display_provider_shadow_push(int x, int y, int w, int h)
{
    return g_backend->present_rect(x, y, w, h) ? OS32_ERR_IO : 0;
}

void display_provider_raster_reset(void) { present_owner = 0; }

/* The selected mode's width; 0 when no backend or mode. */
int display_provider_v1_width(void)
{
    const GfxMode *m = g_backend ? gfx_backend_mode(g_backend) : 0;
    return m ? (int)m->width : 0;
}

/* The OF framebuffer has only packed modes. */
void gfx_planar_present_dirty(int sync) { (void)sync; }
void gfx_planar_present_raster(GFX_RasterPalTable *t) { (void)t; }
#ifdef KDEBUG_MEASURE
void gfx_present_diag(void) { }
#endif
int display_provider_restore_fallback(GfxBackend *b) { return b == &gfx_backend_geforce; }
u32 display_provider_ver_kind(const GfxBackend *b) { return display_provider_ledger(b); }

int display_provider_font_ready(void)
{
    return kcg_module_ready();
}

bool gfx_foreground_due(u32 now) { return pm_geforce_loaded() && geforce_fg_due(now); }
void gfx_foreground_poll(void) { if (pm_geforce_loaded()) geforce_foreground_poll(); }
void gfx_owner_exit(int id) { (void)id; }
