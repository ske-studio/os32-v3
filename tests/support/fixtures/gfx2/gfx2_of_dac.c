#include "sys/hal/gfx/palette.h"

/* Included by the OF session model. Each DAC mode starts in a fresh process. */
static void expect_color_message(unsigned pos, unsigned index, unsigned r, unsigned g, unsigned b, const char *message)
{
    unsigned values[] = {index, r, g, b};
    for (unsigned j = 0; j < 4; ++j)
        check(of_io.writes[pos+j].va == PPC_BOOT_DAC_VA + (j ? 0x409 : 0x408) &&
              of_io.writes[pos+j].value == values[j], message);
}

static void expect_color(unsigned pos, unsigned index, unsigned r, unsigned g, unsigned b)
{
    expect_color_message(pos, index, r, g, b, "DAC byte sequence");
}

static void check_gray(void)
{
    unsigned seen[256] = {0}, count = 0;
    for (unsigned v = 0; v < 256; ++v) {
        u32 rgb = gfx2_pal[gfx2_px_quantize(v * 0x010101u, gfx2_pal, 256)];
        check(rgb == (rgb & 255) * 0x010101u, "DAC neutral gray");
        if (!seen[rgb & 255]++) ++count;
    }
    check(count == 31, "DAC gray levels");
}

static void check_console_colors(const char *message)
{
    if (!boot_dev.dac_va) {
        check(!of_io.loads && !of_io.stores, message);
        return;
    }
    check(of_io.stores >= 1024 && of_io.stores <= sizeof(of_io.writes) / sizeof(of_io.writes[0]), message);
    for (unsigned i = 0; i < 256; ++i)
        expect_color_message(of_io.stores - 1024 + 4*i, i,
                             clut[i][0] >> 2, clut[i][1] >> 2, clut[i][2] >> 2, message);
}

static void check_dac(int which)
{
    static u8 aperture[PAGE_SIZE + P*H] __attribute__((aligned(PAGE_SIZE)));
    u8 *pixel = aperture + 4 + (H-1)*P;
    boot_dev.fb_va = (u32)(aperture + 4);
    boot_dev.dac_va = which == '0' ? 0 : PPC_BOOT_DAC_VA;
    of_io.mode = which == '8' ? 0x20 : 0x01;
    for (unsigned i = 0; i < 256; ++i) {
        clut[i][0] = i;
        clut[i][1] = 128;
        clut[i][2] = 3;
    }
    boot_colors.clut = clut;
    if (which >= 'a' && which <= 'd') {
        boot_colors.foreground = which == 'a' || which == 'c' ? 255 : 0;
        boot_colors.background = 255 - boot_colors.foreground;
        if (which == 'c' || which == 'd') boot_dev.dac_va = 0;
        for (unsigned i = 0; i < 256; ++i) {
            unsigned v = boot_colors.foreground ? i : 255 - i;
            clut[i][0] = (v >> 5) * 255 / 7;
            clut[i][1] = ((v >> 2) & 7) * 255 / 7;
            clut[i][2] = (v & 3) * 85;
        }
        gui = 0;
        check(!pm_console_text_start() && cui, "DAC console start");
        check_console_colors("DAC console start colors");
        cui = 0;
        gfx_init();
        check(gfx_is_started(), "DAC console app entry");
        of_io.stores = 0;
        display_provider_console_return();
        check(cui, "DAC console return");
        check_console_colors("DAC console return colors");
        return;
    }
    display_provider_boot_reserve(0, bind_boot);
    check(bound_client && of_fb_ready(), "DAC boot bind");
    if (boot_dev.dac_va) {
        check(of_io.loads == 1 && of_io.read_va == PPC_BOOT_DAC_VA + 0x508 &&
              of_io.stores == 1024, "DAC boot count");
        expect_color(0, 0, 0, which == '8' ? 128 : 32, which == '8' ? 3 : 0);
    }
    of_io.stores = 0;
    u8 index = 21;
    u32 color = 0xff8003;
    check(!of_fb_row(0, 0, H-1, 1, &index) && *pixel == index, "DAC initial pixel");
    u32 commits = gfx_counters.commits;
    check(!of_fb_apply_palette(0, index, 1, &color), "DAC V2");
    if (!boot_dev.dac_va) {
        check(!of_io.loads && !of_io.stores && *pixel == 255 &&
              gfx_counters.commits == commits + 1, "DAC fixed CLUT repaint");
        of_fb_enter_frame();
        for (unsigned i = 0; i < 256; ++i)
            check(gfx2_pal[i] == ((i << 16) | 0x8003), "DAC fixed table");
        check(!of_io.stores, "DAC fixed no writes");
        return;
    }
    check(of_io.stores == 4 && *pixel == index && gfx_counters.commits == commits,
          "DAC direct update");
    if (which == '8') {
        expect_color(0, index, 255, 128, 3);
        return;
    }
    expect_color(0, index, 63, 32, 0);
    of_io.stores = 0;
    check(!of_fb_restore_palette(2, 1, (u8[]){15,8,0}) && of_io.stores == 4, "DAC v1");
    expect_color(0, 2, 63, 34, 0);

    of_fb_unbind();
    of_io.stores = 0;
    gfx_backend_of_fb.prepare();
    check(of_io.stores == 1024, "DAC rebind");
    of_io.stores = 0;
    check(!of_fb_apply_palette(0, index, 1, &color) && of_io.stores == 4, "DAC rebound set");
    expect_color(0, index, 63, 32, 0);

    static const u32 black[240];
    of_io.stores = 0;
    check(!of_fb_apply_palette(0, 16, 240, black) && of_io.stores == 960, "DAC lease");
    of_io.stores = 0;
    gfx_backend_of_fb.leave();
    check(of_io.stores == 1024, "DAC leave range");
    for (unsigned i = 0; i < 256; ++i)
        expect_color(i*4, i, i >> 2, 32, 0);

    for (unsigned fg = 0; fg <= 255; fg += 255) {
        boot_colors.foreground = fg;
        boot_colors.background = 255 - fg;
        for (unsigned i = 0; i < 256; ++i) {
            unsigned v = fg ? i : 255 - i;
            clut[i][0] = (v >> 5) * 255 / 7;
            clut[i][1] = ((v >> 2) & 7) * 255 / 7;
            clut[i][2] = (v & 3) * 85;
        }
        of_io.stores = 0;
        of_fb_enter_frame();
        check(of_io.stores == 1024, "DAC re-entry");
        for (unsigned i = 0; i < 256; ++i) {
            u32 rgb = gfx_palette_default256(i);
            check(gfx2_pal[i] == rgb, "DAC kernel table");
            expect_color(4*i, i, rgb >> 18, (rgb >> 10) & 63, (rgb >> 2) & 63);
            if (i < 16) {
                const PaletteEntry *p = &palette_get_all()[i];
                check(((p->r << 16) | (p->g << 8) | p->b) * 17u == rgb, "DAC shadow");
            }
        }
        check_gray();
        of_io.stores = 0;
        gfx_backend_of_fb.leave();
        for (unsigned i = 0; i < 256; ++i)
            expect_color(4*i, i, clut[i][0] >> 2, clut[i][1] >> 2, clut[i][2] >> 2);
    }
}
