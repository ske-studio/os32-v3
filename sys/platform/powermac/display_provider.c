#include "sys/dev/video/of_fb/of_fb_kind.h"
#include "platform_gfx_init.h"
#include "display_provider.h"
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

_Static_assert(GFX2_KIND_OF_FB == LEDGER_SF_OF_FB, "of_fb ledger kind");
static GfxSyncCtx *of_fb_sync[2];

GfxBackend gfx_backend_unsupported = { .name = "none" };
static int of_fb_session_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    GfxBackend *be = provider;
    return be->v2->palette(be->v2->ctx, first, count, rgb);
}

const struct gfx_provider *display_provider_for(const GfxBackend *be)
{
    static const struct gfx_provider of = { .leave_on_switch = true, .v1 = &gfx_backend_of_fb, .kind = GFX2_KIND_OF_FB, .sync = of_fb_sync,
       .scan_pool = GFX2_POOL_SYSMEM, .driver = "of_fb", .connector_type = GFX2_CONN_VGA, .apply_palette = of_fb_session_palette };
    static const struct gfx_provider unsupported = { .v1 = &gfx_backend_unsupported };
    if (be == of.v1) return &of;
    return be == unsupported.v1 ? &unsupported : NULL;
}

int display_provider_set_palette(GfxBackend *be, int first, int count, const u8 *rgb)
{
    (void)be;
    return of_fb_palette(first, count, rgb);
}

int display_provider_restore_palette(GfxBackend *be, int first, int count, const u8 *rgb)
{
    (void)be;
    return of_fb_restore_palette(first, count, rgb);
}

static struct of_fb_desc saved;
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
static void enter(void)
{
    display_text_hide();
    if (of_fb_ready() && gfx_is_started()) of_fb_enter_frame();
}
static void leave(void) { of_fb_leave_palette(); }
static void shutdown(void)
{
    struct gfx2_adapter *a = gfx2_active();
    /* Unbinding invalidates targets and submissions from this OF session. */
    if (of_fb_ready() && a && a->kind == GFX2_KIND_OF_FB) a->gen++;
    (void)gfx2_sync_publish(GFX2_KIND_OF_FB, 0, 0);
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
    (void)gfx2_sync_publish(GFX2_KIND_OF_FB, 0, sync_ctx);
}
int display_provider_builtin_pref(void)
{
    return saved.display ? 0 : -1;
}
int display_provider_preference(void) { return 0; }
u32 display_provider_key(const GfxBackend *be)
{
    return be == &gfx_backend_of_fb && (saved.display || of_fb_ready()) ? LEDGER_OWNER_GFX : 0;
}
int display_provider_probe(GfxBackend *be) { (void)be; prepare(); return of_fb_ready(); }
int display_provider_initialized(GfxBackend *be) { (void)be; return of_fb_ready(); }
void display_provider_cancel(GfxBackend *be) { (void)be; }
int display_provider_select(int pref, int legacy200, GfxBackend *only, display_try_fn try_one)
{
    (void)pref;
    return try_one(only ? only : &gfx_backend_of_fb, legacy200);
}
u32 display_provider_ledger(const GfxBackend *be)
{
    const struct gfx_provider *device = display_provider_for(be);
    return device ? device->kind : 0;
}

const struct gfx_provider *display_provider_by_kind(u32 kind)
{
    return kind == GFX2_KIND_OF_FB ? display_provider_for(&gfx_backend_of_fb) : NULL;
}
void display_provider_boot_reserve(int pref, void (*bind_client)(void))
{
    const struct pm_rh_fb *fb = pm_rh_full_framebuffer();
    const struct ppc_boot_devices *dev = ppc_boot_devices();
    struct ledger_surface sf = {0};
    u32 pfn, rid, bytes, pages, offset;
    (void)pref;
    if (saved.display || !fb || !dev || dev->fb_full_rc != PM_RH_FULL_OK ||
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
    pages = (offset + bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    struct ledger_resource r = {.decode_first = fb->pa / PAGE_SIZE,
        .decode_end = fb->pa / PAGE_SIZE + pages, .bus = LEDGER_BUS_FIXED,
        .width_basis = LEDGER_WB_GLUE_CONST};
    u32 owner, sid;
    if (ledger_device_commit(DEVRES_GROUP_FIXED, &r, 1, &owner, &rid) ||
        !ledger_resource_set_map(rid, r.decode_first, r.decode_end)) return;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, (int)pages,
            MEM_POOL_BASE / PAGE_SIZE, platform_gfx_surface_end(), LEDGER_TOP_DOWN, &pfn)) return;
    kmemset(P2V(pfn * PAGE_SIZE), 0, pages * PAGE_SIZE);
    sf = (struct ledger_surface){.first = pfn, .npages = pages,
        .width = fb->width, .height = fb->height, .pitch = fb->stride,
        .owner = LEDGER_OWNER_BOOT, .backing = LEDGER_SB_RAM,
        .backend = LEDGER_SF_OF_FB, .role = LEDGER_ROLE_CLIENT,
        .format = GFX_BB_PACKED8, .planes = 1, .cache = LEDGER_CACHE_WB,
        .perm_max = LEDGER_PERM_RW};
    if (!ledger_surface_create(&sf, &sid)) {
        (void)pgalloc_free_n_owner(LEDGER_OWNER_BOOT, pfn, (int)pages);
        return;
    }
    sf.first = r.decode_first; sf.owner = LEDGER_OWNER_GFX;
    sf.plane_offset[0] = offset;
    sf.backing = LEDGER_SB_MMIO; sf.role = LEDGER_ROLE_DISPLAY;
    sf.cache = LEDGER_CACHE_UC; sf.perm_max = LEDGER_PERM_NONE;
    if (!ledger_surface_create(&sf, 0)) {
        (void)ledger_surface_release(sid);
        return;
    }
    bind_client();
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
    struct ledger_surface *s = ledger_surface_find(LEDGER_SF_OF_FB, LEDGER_ROLE_DISPLAY);
    return !plane && s ? s->first : 0;
}
int display_provider_register_selected(const struct gfx_provider *device)
{
    if (!device || !device->kind) return 0;
    int rc = gfx2_adapter_register(device, GFX2_AF_ACTIVE);
    return rc == OS32_ERR_NOSYS ? 0 : rc;
}

int display_provider_client_before_init(const GfxBackend *b) { return b == &gfx_backend_of_fb; }
int display_provider_init_failed(GfxBackend *b) { (void)b; shutdown(); return -1; }
int display_provider_idle_safe(int pref) { (void)pref; return 0; }
void display_provider_prepare_failed(GfxBackend *b) { (void)b; shutdown(); }
/* App IDs start at one. Only a successful public init grants permission. */
static int present_owner;
static u32 present_generation;

int display_provider_public_init_ok(int owner)
{
    struct gfx2_adapter *a = gfx2_active();
    if (!a || a->kind != GFX2_KIND_OF_FB || a->state != GFX2_AD_OK || !of_fb_ready())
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
           a && a->kind == GFX2_KIND_OF_FB && a->state == GFX2_AD_OK &&
           of_fb_ready() && present_generation == a->gen;
}

int display_provider_shadow_push(int x, int y, int w, int h)
{
    return of_fb_present(x, y, w, h) ? OS32_ERR_IO : 0;
}

void display_provider_raster_reset(void) { present_owner = 0; }

/* The selected mode's width; 0 when no backend or mode (e.g. the "none" backend). */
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
int display_provider_restore_fallback(GfxBackend *b) { (void)b; return 0; }
u32 display_provider_ver_kind(const GfxBackend *b) { (void)b; return GFX_VER_UNKNOWN; }

/* The GUI ownership handoff audits the physical ledger on PowerMac. */
int kselftest_run_audit(const char *tag)
{
    return !ledger_selfcheck(tag);
}

int display_provider_font_ready(void)
{
    return kcg_module_ready();
}

bool gfx_foreground_due(u32 now) { (void)now; return false; }
void gfx_foreground_poll(void) { }
void gfx_owner_exit(int id) { (void)id; }
