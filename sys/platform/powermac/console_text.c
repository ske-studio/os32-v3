#include "endian_dma.h"
#include "pm_console.h"
#include "sys/arch/ppc/kernel_boot.h"
#include "sys/dev/video/rage128/rage128_module.h"
#include "gfx_hal.h"
#include "display_provider.h"
#include "console_backend.h"
#include "unicode_file.h"
#include "display_text.h"
#include "sys/kern/console/font_source_kcg.h"
#include "sys/hal/gfx/gfx.h"
#include "sys/kern/console/gfx_console.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "sys/hal/input/mouse_pointer_contract.h"
#include "platform_display_fallback.h"
#include "config.h"
#include "sys/kern/init/sysconfig.h"
#include "sys/kern/kstring.h"
#include "lib/bootjson.h"
#include "console.h"
#include "text_screen.h"
#include "kprintf.h"
#include "rh_observe.h"
#include "sys/kern/exec/appslot.h"

#define KBOOT_ATTR 0x07

static struct gfx_console_target target;
static int pm_text_was_up;

/* The display may belong to the GUI. Write directly to the boot mapping. */
static void fault_line(const char *s, u32 row)
{
    struct r128_scan_view *fb = &pm_scan_view;
    const struct pm_rh_colors *colors = pm_rh_full_colors();
    volatile u8 *base = fb->va;
    u32 cpp = fb->pixel_bytes, on = cpp > 1 ? 0xff : colors->foreground;
    u32 off = cpp > 1 ? 0 : colors->background;
    u32 scale = target.width ? fb->width / target.width : 1;
    if (!scale) scale = 1;   /* the GUI mode is narrower than the text screen */
    if (base && fb->offset_reg) {
        mmio_wr32_le(fb->offset_reg, fb->offset);   /* a flip may still wait for vblank */
    } else if (!base) {
        mmio_wr32_le(fb->offset_reg, 0);
        fb->offset = 0;
        base = fb->va = fb->builtin;
        for (u32 i = 0; i < (PM_RH_TOP + 32 * scale) * fb->stride; i++) base[i] = 0;
    }
    u32 top = PM_RH_TOP + row * 16 * scale;
    if (top + 16 * scale > fb->height) return;
    for (u32 x = 0; *s && x + 8 * scale <= fb->width; x += 8 * scale) {
        u8 glyph[16];
        kcg_file_api.read_ank(*s++, glyph);
        for (u32 y = 0; y < 16 * scale; y++) {
            volatile u8 *dst = base + (top + y) * fb->stride + x * cpp;
            for (u32 i = 0; i < 8 * scale * cpp; i++)
                dst[i] = glyph[y / scale] & (0x80 >> (i / cpp / scale)) ? on : off;
        }
    }
}

static void early_line(const char *s)
{
    pm_rh_text_putc('\n');
    while (*s) pm_rh_text_putc(*s++);
}

void pm_console_fault(const char *title, u32 vector, u32 pc, u32 addr, const char *status, int halt)
{
    char line[64];
    unsigned n = 0;
    while (*title && n < sizeof(line) - 28) line[n++] = *title++;
    u32 values[] = {vector, pc, addr};
    for (unsigned i = 0; i < 3; i++) {
        line[n++] = ' ';
        for (int shift = 28; shift >= 0; shift -= 4)
            line[n++] = "0123456789ABCDEF"[(values[i] >> shift) & 15];
    }
    line[n] = 0;
    if (!pm_text_was_up) {
        early_line(line);
        early_line(status);
        return;
    }
    if (halt) display_provider_fallback()->leave();
    if (halt && pm_scan_view.overlay_reg) mmio_wr32_le(pm_scan_view.overlay_reg, 0);   /* 動画が文の上に出る */
    fault_line(line, 0);
    fault_line(status, 1);
}

void pm_console_text_size(u32 *width, u32 *height)
{
    *width = target.width;
    *height = target.height;
}

static int open_target(void)
{
    struct gfx2_adapter *a = gfx2_active();
    return a ? gfx_console_open(a->index, 0, &target) : -1;
}

static void text_off(const char *step, int rc)
{
    pm_text_was_up = 0;
    pm_console_text_state(1, 0, 0, 0);
    pm_console_detach();
    if (target.sid) (void)gfx_console_close(&target);
    kcg_file_unload();
    kprintf(KBOOT_ATTR, "FB off step=%s rc=%d\r\n", step, rc);
}

static u8 text_index(const struct pm_rh_colors *colors, unsigned grb)
{
    if (!colors->clut) return colors->foreground;
    u8 v = (grb & 2 ? 0xe0 : 0) | (grb & 4 ? 0x1c : 0) | (grb & 1 ? 0x03 : 0);
    return colors->foreground == 255 ? v : 255 - v;
}

static void default_mode_from_config(void)
{
    char key[32];
    unsigned w, h, bpp, hz;
    if (bootcfg_get("GFXMODE", key, sizeof(key)) != 1 ||
        bootjson_mode(key, kstrlen(key), &w, &h, &bpp, &hz) != 1 ||
        (hz != 0 && hz != 60)) return;
    GfxBackend *be = display_provider_fallback();
    for (u16 i = 0; i < be->mode_count; i++) {
        if (be->modes[i].format == GFX_FMT_PACKED8 &&
            be->modes[i].width == w && be->modes[i].height == h) {
            be->default_mode = i;
            return;
        }
    }
}

int pm_console_text_start(void)
{
    char driver[SYS_CFG_ARG_BYTES];
    int pref = bootcfg_get("GFX", driver, sizeof(driver)) == 1 ?
        display_provider_pref_named(driver) : GFX_PREF_AUTO;
    gfx_set_backend_pref(pref);
    display_provider_load_modules();
    int rc = kcg_file_load(SYS_FB_FONT);
    const char *step = "font";
    if (!rc) {
        step = "unicode";
        if (!unicode_file_debug_phys()) rc = -1;
    }
    if (!rc) {
        step = "target";
        gfx_boot_reserve();
        default_mode_from_config();
        pm_rh_text_open(0);   /* ここから先は画面の形が変わりうる */
        rc = gfx_console_init();
        if (!rc) display_provider_fallback()->leave();
        if (!rc) rc = open_target();
    }
    if (!rc) {
        step = "attach";
        rc = pm_console_attach(&target, &kcg_file_api, PM_RH_TOP);
        if (!rc && !con_backend_safe()) rc = -1;
    }
    if (!rc) {
        const struct pm_rh_colors *colors = pm_rh_full_colors();
        u8 ink[8];
        for (unsigned i = 0; i < 8; i++) ink[i] = text_index(colors, i);
        pm_console_set_colors(ink, colors->background);
        step = "clear";
        if (con_backend_safe()) {
            pm_console_text_state(1, 1, 1, target.generation);
            tvram_clear();
            console_hw_cursor_enable();
        }
        if (!con_backend_safe()) rc = -1;
        else kprintf(KBOOT_ATTR, "FB text ready generation=%u fg=%u bg=%u\r\n",
                     target.generation, colors->foreground, colors->background);
    }
    if (rc) text_off(step, rc);
    else pm_text_was_up = 1;
    return rc;
}

void display_provider_console_return(void)
{
    if (!pm_text_was_up || pm_console_text_ready()) return;
    int rc = gfx_console_close(&target);
    if (rc) kprintf(KBOOT_ATTR, "FB close rc=%d\r\n", rc);
    target = (struct gfx_console_target){0};
    rc = gfx_console_init();
    const struct pm_rh_colors *colors = pm_rh_full_colors();
    /* Restore the text indices in the legacy shadow and fixed CLUT mapping. */
    for (unsigned grb = 0; !rc && colors->clut && grb < 8; grb++) {
        u8 i = text_index(colors, grb);
        rc = display_provider_restore_palette(g_backend, i, 1, colors->clut[i]);
    }
    if (!rc) display_provider_fallback()->leave();
    if (!rc) rc = open_target();
    if (rc) { text_off("target", rc); return; }
    mouse_set_bounds(0, 0, target.width - 1, target.height - 1);
    rc = pm_console_retarget(&target);
    if (rc) { text_off("retarget", rc); return; }
    pm_console_text_state(1, 1, 1, target.generation);
    pm_text_was_up = 1;
    kprintf(KBOOT_ATTR, "FB text ready generation=%u fg=%u bg=%u\r\n",
            target.generation, colors->foreground, colors->background);
}

void display_provider_owner_exit(int id)
{
    if (id == appslot_gfx_owner() && !pm_console_text_ready()) gfx_shutdown();
}
