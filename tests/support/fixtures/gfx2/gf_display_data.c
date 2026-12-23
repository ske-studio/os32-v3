/* gf_display_data §6.1 (EDID) and §11 (recorded i386 TV output). */
#include "../fail.h"
#include "sys/dev/video/geforce/display/service.c"

static struct gf_production production;
static GeforceModuleContext module_ctx;
const GeforceModuleContext *geforce_context = &module_ctx;

static i32 port(void *p, u8 bus, struct gf4_i2c_port *out) { return GF4_ENODEV; }
static i32 admit(void *p, bool open) { return 0; }
static i32 failed(void *p, i32 cause, u32 dl) { return 0; }
static i32 changed(void *p, u8 head, const struct gf3_surface *s) { return 0; }
static struct gf4_links links = {
    .i2c_port = port, .admission = admit, .failed = failed, .scan_changed = changed
};
struct gf4_links *gf4_links_table(void) { return &links; }
const struct gf4_exec_ops *gf4_exec_table(void)
{
    static const struct gf4_exec_ops ops;
    return &ops;
}

struct gf3_service *gf3_service_get(struct gf2_chan *ch) { __builtin_trap(); }
i32 gf4_service_suspend(struct gf4_ctx *c, u32 dl) { __builtin_trap(); }
i32 gf4_service_restart(struct gf4_ctx *c, u32 dl) { __builtin_trap(); }
i32 gf4_service_recover(struct gf4_ctx *c, u32 dl) { __builtin_trap(); }
i32 gf4_display_restore(struct gf4_ctx *c, const struct gf4_saved *s, u32 dl)
{
    __builtin_trap();
}

static const u32 hfilter[5][4][7] = {
    { /* H1 */
        {0x00008000, 0x00007000, 0x00006600, 0x00006400, 0x00006600, 0x00007000, 0x00008000},
        {0x8000ea00, 0x8000e800, 0x00000400, 0x00003000, 0x00006200, 0x00008800, 0x00009800},
        {0x8000da00, 0x8000ce00, 0x8000c600, 0x8000c400, 0x8000c600, 0x8000ce00, 0x8000da00},
        {0x00000a00, 0x00000400, 0x8000f400, 0x8000e200, 0x8000d200, 0x8000ca00, 0x8000d200},
    },
    { /* H2 */
        {0x00008000, 0x00006a00, 0x00005e00, 0x00005800, 0x00005e00, 0x00006a00, 0x00008000},
        {0x8000e200, 0x8000d800, 0x8000f600, 0x00002c00, 0x00006400, 0x00009200, 0x0000a200},
        {0x8000d200, 0x8000cc00, 0x8000ca00, 0x8000c800, 0x8000ca00, 0x8000cc00, 0x8000d200},
        {0x00001400, 0x00001200, 0x8000fe00, 0x8000e400, 0x8000cc00, 0x8000bc00, 0x8000be00},
    },
    { /* H3 */
        {0x00008000, 0x00006a00, 0x00005e00, 0x00005a00, 0x00005e00, 0x00006a00, 0x00008000},
        {0x8000e400, 0x8000da00, 0x8000f800, 0x00002c00, 0x00006400, 0x00009200, 0x0000a000},
        {0x8000d200, 0x8000cc00, 0x8000ca00, 0x8000c800, 0x8000ca00, 0x8000cc00, 0x8000d200},
        {0x00001400, 0x00001000, 0x8000fe00, 0x8000e400, 0x8000cc00, 0x8000be00, 0x8000c000},
    },
    { /* H4 */
        {0x00008000, 0x00007600, 0x00007000, 0x00006e00, 0x00007000, 0x00007600, 0x00008000},
        {0x8000f200, 0x8000f600, 0x00001000, 0x00003600, 0x00005e00, 0x00007e00, 0x00009000},
        {0x8000e400, 0x8000d000, 0x8000c400, 0x8000c000, 0x8000c400, 0x8000d000, 0x8000e400},
        {0x8000fe00, 0x8000f800, 0x8000ec00, 0x8000e000, 0x8000d600, 0x8000d800, 0x8000e400},
    },
    { /* H5 */
        {0x00008000, 0x00008600, 0x00008800, 0x00008a00, 0x00008800, 0x00008600, 0x00008000},
        {0x00000800, 0x00001e00, 0x00003200, 0x00004400, 0x00005400, 0x00006600, 0x00007800},
        {0x8000fa00, 0x8000d200, 0x8000ba00, 0x8000b200, 0x8000ba00, 0x8000d200, 0x8000fa00},
        {0x8000e200, 0x8000d600, 0x8000d400, 0x8000da00, 0x8000e600, 0x8000fc00, 0x00001800},
    },
};

static const u32 vfilter[7][4][7] = {
    { /* V1 */
        {0x00008000, 0x00008000, 0x00008000, 0x00008000, 0x00008000, 0x00008000, 0x00008000},
        {0x00002000, 0x00002a00, 0x00003400, 0x00004000, 0x00004c00, 0x00005600, 0x00006000},
        {0x00003c00, 0x00002c00, 0x00002200, 0x00002000, 0x00002200, 0x00002c00, 0x00003c00},
        {0x8000f800, 0x8000fe00, 0x00000600, 0x00001000, 0x00001e00, 0x00003000, 0x00004400},
    },
    { /* V2 */
        {0x00008000, 0x00008200, 0x00008200, 0x00008200, 0x00008200, 0x00008200, 0x00008000},
        {0x00001e00, 0x00002800, 0x00003400, 0x00004000, 0x00004c00, 0x00005800, 0x00006400},
        {0x00003200, 0x00002000, 0x00001600, 0x00001200, 0x00001600, 0x00002000, 0x00003200},
        {0x8000f200, 0x8000f800, 0x8000fe00, 0x00000a00, 0x00001800, 0x00002a00, 0x00003e00},
    },
    { /* V3 */
        {0x00008000, 0x00008000, 0x00008000, 0x00008000, 0x00008000, 0x00008000, 0x00008000},
        {0x00002200, 0x00002a00, 0x00003600, 0x00004000, 0x00004a00, 0x00005600, 0x00005e00},
        {0x00004000, 0x00003000, 0x00002800, 0x00002400, 0x00002800, 0x00003000, 0x00004000},
        {0x8000fa00, 0x00000000, 0x00000800, 0x00001200, 0x00002000, 0x00003000, 0x00004400},
    },
    { /* V4 */
        {0x00007c00, 0x00007e00, 0x00007e00, 0x00007e00, 0x00007e00, 0x00007e00, 0x00007c00},
        {0x00002600, 0x00002e00, 0x00003600, 0x00004000, 0x00004800, 0x00005000, 0x00005600},
        {0x00005a00, 0x00004e00, 0x00004600, 0x00004400, 0x00004600, 0x00004e00, 0x00005a00},
        {0x00000800, 0x00000e00, 0x00001800, 0x00002200, 0x00003000, 0x00003e00, 0x00005000},
    },
    { /* V5 */
        {0x00007e00, 0x00007e00, 0x00008000, 0x00008000, 0x00008000, 0x00007e00, 0x00007e00},
        {0x00002400, 0x00002c00, 0x00003600, 0x00004000, 0x00004800, 0x00005200, 0x00005a00},
        {0x00004e00, 0x00004000, 0x00003800, 0x00003600, 0x00003800, 0x00004000, 0x00004e00},
        {0x00000200, 0x00000800, 0x00001000, 0x00001c00, 0x00002800, 0x00003800, 0x00004a00},
    },
    { /* V6 */
        {0x00007e00, 0x00007e00, 0x00007e00, 0x00007e00, 0x00007e00, 0x00007e00, 0x00007e00},
        {0x00002600, 0x00002e00, 0x00003600, 0x00004000, 0x00004800, 0x00005000, 0x00005a00},
        {0x00005200, 0x00004600, 0x00003e00, 0x00003c00, 0x00003e00, 0x00004600, 0x00005200},
        {0x00000400, 0x00000a00, 0x00001400, 0x00001e00, 0x00002c00, 0x00003a00, 0x00004c00},
    },
    { /* V7 */
        {0x00007a00, 0x00007c00, 0x00007c00, 0x00007c00, 0x00007c00, 0x00007c00, 0x00007a00},
        {0x00002c00, 0x00003200, 0x00003800, 0x00003e00, 0x00004400, 0x00004a00, 0x00005000},
        {0x00007200, 0x00006800, 0x00006400, 0x00006200, 0x00006400, 0x00006800, 0x00007200},
        {0x00001400, 0x00001c00, 0x00002600, 0x00003200, 0x00003e00, 0x00004a00, 0x00005800},
    },
};

static const u32 ctv[38] = {
    0x1260394, 0x0, 0x0, 0x622, 0x66b0021, 0x6004a,
    0x1210626, 0x8170000, 0x70004, 0x70016, 0x70017, 0x40f0018,
    0x702e8, 0x81702ed, 0xfff, 0xfff, 0xfff, 0xfff,
    0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0x0,
    0x2e40001, 0x58, 0x2e001e, 0x258012c, 0xa0aa04ec, 0x30,
    0x810c0039, 0x12c0300, 0xc0002039, 0x600, 0x32060039, 0x0,
    0x0, 0x0,
};

struct sd_mode {
    struct gf4_timing timing;
    unsigned hfilter, vfilter; /* one-based indices from §11 */
};

static const struct sd_mode pal[] = {
    {{28656, 720, 776, 856, 960, 576, 576, 588, 597, 3}, 1, 1},
    {{12320, 320, 344, 392, 560, 400, 400, 404, 440, 11}, 2, 2},
    {{14728, 320, 344, 392, 560, 480, 480, 492, 526, 11}, 2, 2},
    {{20096, 400, 432, 496, 640, 600, 600, 606, 628, 8}, 2, 2},
    {{23100, 640, 672, 768, 880, 480, 480, 492, 525, 3}, 3, 2},
    {{25200, 720, 752, 872, 960, 480, 480, 493, 525, 3}, 1, 2},
    {{32136, 800, 840, 920, 1040, 600, 600, 604, 618, 0}, 4, 3},
    {{54163, 1024, 1064, 1200, 1344, 768, 768, 777, 806, 3}, 5, 4},
};

static const struct sd_mode ntsc[] = {
    {{30209, 720, 752, 872, 960, 480, 480, 493, 525, 3}, 1, 1},
    {{14768, 320, 344, 392, 560, 400, 400, 404, 440, 11}, 2, 2},
    {{17654, 320, 344, 392, 560, 480, 480, 492, 526, 11}, 2, 2},
    {{24090, 400, 432, 496, 640, 600, 600, 606, 628, 8}, 2, 2},
    {{27692, 640, 672, 768, 880, 480, 480, 492, 525, 3}, 3, 1},
    {{34352, 720, 776, 856, 960, 576, 576, 588, 597, 3}, 1, 5},
    {{38524, 800, 840, 920, 1040, 600, 600, 604, 618, 0}, 4, 6},
    {{64930, 1024, 1064, 1200, 1344, 768, 768, 777, 806, 3}, 5, 7},
};

static const struct gf4_timing hd720p[] = {
    {74250, 1280, 1349, 1357, 1650, 720, 725, 730, 750, 0},
    {20000, 640, 664, 720, 800, 400, 403, 409, 417, 1},
    {23750, 640, 664, 720, 800, 480, 483, 487, 500, 1},
    {26750, 720, 744, 808, 896, 480, 483, 493, 500, 1},
    {32750, 720, 752, 816, 912, 576, 579, 586, 599, 1},
    {38250, 800, 832, 912, 1024, 600, 603, 607, 624, 1},
};

static const struct gf4_timing edid_timings[] = {
    {108000, 1280, 1328, 1440, 1688, 1024, 1025, 1028, 1066, 0},
    {25175, 640, 656, 752, 800, 480, 490, 492, 525, 3},
    {65000, 1024, 1048, 1184, 1344, 768, 771, 777, 806, 3},
    {74250, 1280, 1390, 1430, 1650, 720, 725, 730, 750, 0},
    {148500, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, 0},
};

static bool equal(const void *left, const void *right, unsigned size)
{
    const u8 *a = left, *b = right;
    for (unsigned i = 0; i < size; ++i)
        if (a[i] != b[i]) return false;
    return true;
}

static void checksum(u8 block[128])
{
    for (unsigned i = 0; i < 127; ++i) block[127] -= block[i];
}

static int check_edid(const struct gf4_data_ops *data)
{
    u8 base[128] = {
        0, 255, 255, 255, 255, 255, 255, 0,
        [18] = 1, 3, [24] = 2, [35] = 0x20, 0x08,
        [54] = 0x30, 0x2a, 0, 0x98, 0x51, 0, 0x2a, 0x40, 0x30,
               0x70, 0x13, 0, 0, 0, 0, 0, 0, 0x1e,
        [75] = 0x10, [93] = 0x10, [111] = 0x10, [126] = 1,
    };
    u8 cta[128] = {2, 3, 7, 0, 0x42, 0x04, 0x10};
    struct gf4_edid_state e = {0};
    for (unsigned i = 38; i < 54; ++i) base[i] = 1;
    checksum(base);
    checksum(cta);
    if (data->edid_modes(base, 0, &e) || e.version != 1 || e.size != sizeof(e) ||
        !e.base_valid || e.digital || e.extensions != 1 || e.next_block != 1 ||
        e.dtd_seen != 1 || e.truncated || e.last_rc || e.ntiming != 3 ||
        e.preferred || !equal(e.timing, edid_timings, 3 * sizeof(e.timing[0]))) FAIL("EDID base");
    if (data->edid_modes(cta, 1, &e) || e.ntiming != 5 || e.preferred ||
        e.next_block != 2 || e.dtd_seen != 1 || e.last_rc ||
        !equal(e.timing, edid_timings, sizeof(edid_timings))) FAIL("CTA timings");
    if (data->edid_modes(cta, 1, &e) != -408 || e.ntiming != 5) FAIL("EDID rejection");
    ++base[127];
    if (data->edid_modes(base, 0, &e) != -406 || e.ntiming || e.base_valid) FAIL("EDID rejection (invalid base)");
    return 0;
}

static const struct gf4_tv_state zero_tv;

static void seed_tv_state(struct gf4_tv_state *state)
{
    u8 *bytes = (u8 *)state;
    for (unsigned i = 0; i < sizeof(*state); ++i) bytes[i] = 0xa5;
}

static const u32 ptv[2][14] = {
    {0x13111100, 0, 0xe140, 0x808010, 0x2d00000, 0xe8e0, 0x1710,
     0x1200000, 0, 0, 0, 0, 0x1e00000, 0x33},
    {0x13111100, 0, 0xe140, 0x808010, 0x2d00000, 0xe8e0, 0x1710,
     0xf00000, 0, 0, 0, 0, 0x1e00000, 0x13},
};

static int check_tv(const struct gf4_data_ops *data)
{
    static const unsigned counts[] = {8, 8, 8, 8, 8, 8, 8, 3, 8, 4, 6, 9};
    struct gf4_edid_state e = {0};
    struct gf4_tv_state s;
    for (unsigned norm = 0; norm < 12; ++norm) {
        if (data->tv_modes(norm, &e) || !e.base_valid || e.ntiming != counts[norm])
            FAIL("TV enumeration");
        if (norm != 0 && norm != 4 && norm != 10) continue;
        if (e.version != 1 || e.preferred) FAIL("TV enumeration (version)");
        const struct sd_mode *sd = norm == 0 ? pal : ntsc;
        for (unsigned i = 0; i < e.ntiming; ++i) {
            const struct gf4_timing *want = norm == 10 ? &hd720p[i] : &sd[i].timing;
            if (!equal(&e.timing[i], want, sizeof(*want))) FAIL("TV timing");
            seed_tv_state(&s);
            if (data->tv_state(norm, &e.timing[i], &s) || s.version != 1 ||
                s.size != sizeof(s) || s.norm != norm) FAIL("TV state");
            if (!equal(s.hfilter2, zero_tv.hfilter2, sizeof(s.hfilter2))) FAIL("TV state (horizontal filter)");
            if (norm == 10) {
                if (!equal(s.ctv, ctv, sizeof(ctv))) FAIL("CTV coefficients");
                if (!equal(s.enc, zero_tv.enc, sizeof(s.enc)) ||
                    !equal(s.ptv, zero_tv.ptv, sizeof(s.ptv)) ||
                    !equal(s.hfilter, zero_tv.hfilter, sizeof(s.hfilter)) ||
                    !equal(s.vfilter, zero_tv.vfilter, sizeof(s.vfilter))) FAIL("TV state (vertical filter)");
            } else {
                if (!equal(s.hfilter, hfilter[sd[i].hfilter - 1], sizeof(s.hfilter)) ||
                    !equal(s.vfilter, vfilter[sd[i].vfilter - 1], sizeof(s.vfilter))) FAIL("TV filter coefficients");
                if (!equal(s.ptv, ptv[norm == 4], sizeof(s.ptv)) ||
                    !equal(s.ctv, zero_tv.ctv, sizeof(s.ctv)) ||
                    s.enc[0] != (norm == 4 ? 0x21 : 0x2a)) FAIL("TV state (encoder)");
            }
        }
    }

    struct gf4_edid_state saved_e = e;
    struct gf4_tv_state rejected_s;
    seed_tv_state(&rejected_s);
    struct gf4_tv_state saved_s = rejected_s;
    struct gf4_timing interlaced = pal[0].timing;
    interlaced.flags |= GF4_INTERLACE;
    if (data->tv_modes(12, &e) != -401 || !equal(&e, &saved_e, sizeof(e))) FAIL("TV rejection");
    if (data->tv_state(0, &interlaced, &rejected_s) != -402 ||
        !equal(&rejected_s, &saved_s, sizeof(rejected_s))) FAIL("TV rejection (TV)");
    return 0;
}

static int check_service(void)
{
    struct gf_display_context *legacy = &production.display;
    if (gf4_service_init(0, legacy) != GF4_EINVAL ||
        gf4_service_init(&production, 0) != GF4_EINVAL) FAIL("service wiring (missing legacy)");
    if (gf4_service_init(&production, legacy)) FAIL("service wiring (init)");
    struct gf4_ctx *ctx = legacy->display4;
    if (!ctx || ctx->state != &gf4_display_state || links.owner != ctx) FAIL("service wiring (owner)");
    struct gf4_state *state = ctx->state;
    if (state->version != 2 || state->size != sizeof(*state) || state->nmodes) FAIL("service wiring (state)");
    state->nmodes = 1;
    state->modes[0].id = 7;
    const struct gf4_data_ops *data = ctx->data;
    if (!data || data->version != 4 || !data->range_modes || data->size != sizeof(*data) ||
        !data->edid_modes || !data->edid_range || !data->tv_state || !data->tv_modes) FAIL("service wiring");
    /* A fresh ctx would reuse the same addresses but reset the mode ID. */
    const u32 next_mode_id = 42;
    ctx->next_mode_id = next_mode_id;
    if (gf4_service_init(&production, legacy) || legacy->display4 != ctx ||
        ctx->state != state || state->nmodes != 1 || state->modes[0].id != 7 ||
        ctx->data != data || ctx->next_mode_id != next_mode_id)
        FAIL("service wiring (repeat init)");
    struct gf4_edid_state e = {0};
    struct gfx_monitor_range r = {30,50,56,61,40000};
    data->range_modes(&r,&e);
    if (e.ntiming!=4 || e.timing[0].khz!=25175 || e.timing[1].khz!=36000 ||
        e.timing[2].khz!=40000 || e.timing[3].khz!=33750) FAIL("filtered range pixel clocks");
    e.ntiming=0;
    r=(struct gfx_monitor_range){15,200,40,200,400000};
    data->range_modes(&r,&e);
    if (e.ntiming!=28) FAIL("full range mode count");
    for (u32 i=0;i<e.ntiming;i++)
        if (e.timing[i].flags&(GF4_INTERLACE|GF4_DBLSCAN) || e.timing[i].khz==73250)
            FAIL("full range excluded modes");
    int rc = check_edid(data);
    return rc ? rc : check_tv(data);
}

void _start(void)
{
    int rc = check_service();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
