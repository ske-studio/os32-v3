/* The aperture has two protected rows and padding on every row. A separate
 * CLIENT permits distinguishing dirty DRAW pixels from committed neighbours. */
#define OF_FB_HALF_MIN_W 4
#define OF_FB_HALF_MIN_H 2
#include "sys/dev/video/of_fb/backend_of_fb.c"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "tests/support/fixtures/fm_control/check.h"
#include "kstring.h"

enum { WIDTH = 8, HEIGHT = 5, PITCH = 16, SHADOW_PITCH = 12 };
static u8 aperture[HEIGHT][PITCH] __attribute__((aligned(4)));
static u8 shadow[HEIGHT][SHADOW_PITCH];
static u8 clut[256][3];
static u8 pages[2][PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static unsigned used;
GfxCounters gfx_counters;
int vram_scroll_y;
int gfx_current_height;
volatile u32 tick_count;

u32 pgalloc_arena_end(void) { return ~0u; }
u32 pgalloc_limit_pfn(void) { return ~0u; }
int pgalloc_alloc_n_owner(u32 owner, int n, u32 first, u32 end, u32 flags, u32 *pfn)
{
    if (used == 2 || n != 1) return 0;
    *pfn = V2P(pages[used++]) / PAGE_SIZE;
    return 1;
}
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    check(used && n == 1 && pfn == V2P(pages[used - 1]) / PAGE_SIZE, "page release");
    --used;
    return 1;
}

struct gfx2_adapter *gfx2_active(void) { __builtin_trap(); }
static struct gfx2_adapter adapter = {.v1 = &gfx_backend_of_fb, .state = GFX2_AD_OK};
struct gfx2_adapter *gfx2_adapter_get(u32 index) { return index ? NULL : &adapter; }
static unsigned legacy_writes, color_writes;
void palette_shadow_set(int index, u8 r, u8 g, u8 b)
{
    check(index == legacy_writes++ && index < 16 && r == (index+8)/17 && !g && !b,
          "OF legacy CLUT");
}
void gfx2_pal_set(u32 first, u32 count, const u32 *colors)
{
    check(first == color_writes++ && first < 256 && count == 1 &&
          colors[0] == (u32)clut[first][0]<<16, "OF CLUT publication");
}
int v1_bridge_begin(u32 role, u32 access) { __builtin_trap(); }
void v1_bridge_end(u32 role, u32 access, u32 fence) { __builtin_trap(); }
void *kmalloc(u32 bytes) { __builtin_trap(); }
void kfree(void *p) { __builtin_trap(); }
void idle_wait_step(void) { __builtin_trap(); }

static int closed(void) { return 0; }

void _start(void)
{
    GfxBackend *be = &gfx_backend_of_fb;
    const struct native_ops *ops = be->native_ops;
    struct of_fb_desc d = {.display = aperture[0], .shadow = shadow[0],
        .width = WIDTH, .height = HEIGHT, .pitch = PITCH, .bytes = sizeof(aperture),
        .shadow_pitch = SHADOW_PITCH, .shadow_bytes = sizeof(shadow), .protected_rows = 2,
        .clut = clut, .palette_allowed = closed};
    for (unsigned i = 0; i < 256; ++i) clut[i][0] = i;
    /* 126 and 128 are equally close to 127. */
    clut[127][0] = 255;
    kmemset(aperture, 0xab, sizeof(aperture));
    check(!of_fb_bind(&d), "OF aperture");
    shadow[2][0] = 7;
    check(!of_fb_present(0, 2, 1, 1), "raw present");
    GFX2_ModeInfo mode = {.id = 1, .w = WIDTH, .h = HEIGHT, .fmt = GFX2_FMT_INDEX8};
    static u8 pixels[HEIGHT][WIDTH * 4];
    struct gfx2_surf argb = {.w = WIDTH, .h = HEIGHT, .fmt = GFX2_FMT_ARGB8888,
        .pool = GFX2_POOL_SYSMEM, .state = GFX2_ST_IDLE, .kva = pixels[0],
        .pitch = sizeof(pixels[0]), .bytes = sizeof(pixels)};
    check(be->v2->mode_set(be->v2->ctx, 0, 1, &mode, &argb) == OS32_ERR_INVAL,
          "ARGB scanout");
    struct native_screen out;
    check(!ops->bind_screen(be->native_provider, 0, &mode, &out), "bind");
    u8 bytes[4] = {99, 99, 99, 99};
    const struct gfx2_rect pair = {0, 2, 2, 1}, pixel = {1, 2, 1, 1};
    check(!ops->rows(out.ctx, 0, &pair, bytes, sizeof(bytes)) &&
          !bytes[0] && !bytes[1] && aperture[2][0] == 7, "zero DRAW and retained front");
    bytes[0] = 8;
    bytes[1] = 213;
    check(!ops->rows(out.ctx, 1, &pair, bytes, sizeof(bytes)) &&
          !ops->present(out.ctx, &pixel) && aperture[2][0] == 7 &&
          aperture[2][1] == 213, "exact saved span");
    const u32 colors[] = {0, 1, 127, 128, 254, 255};
    const u8 expected[] = {0, 1, 126, 128, 254, 127};
    for (unsigned i = 0; i < sizeof(expected); ++i) {
        u32 rgb = colors[i] << 16;
        check(!be->v2->palette(be->v2->ctx, 213, 1, &rgb), "palette while grant closed");
        check(aperture[2][1] == expected[i], "RGB888 nearest index");
    }
    /* Readback retains logical indices even after the DAC mapping changed. */
    u8 base[2] = {7, 0};
    check(!ops->rows(out.ctx, 0, &pixel, base+1, WIDTH) && base[0]==7 && base[1]==213 &&
          aperture[2][1]==127, "logical base after partial present");
    u8 span[] = {17, 23, 42};
    check(!ops->front_row(out.ctx, 3, 4, 3, span) &&
          !ops->front_row(out.ctx, 7, 4, 1, span + 2), "OF row");
    for (unsigned i = 0; i < WIDTH; ++i) {
        u8 want = i == 7 ? 42 : i >= 3 && i < 6 ? span[i-3] : 0;
        check(saved[4*WIDTH+i] == want && aperture[4][i] == want, "OF row span");
    }
    /* Both edges share a word with a previously committed nonzero pixel. */
    check(!ops->front_row(out.ctx, 4, 4, 3, span) &&
          aperture[4][3] == 17 && aperture[4][4] == 17 && aperture[4][6] == 42 &&
          aperture[4][7] == 42, "committed edge pixels");
    check(!ops->front_row(out.ctx, 1, 0, 1, span) && saved[1] == 17 &&
          aperture[0][1] == 0xab, "protected row");
    of_fb_scroll(1);
    check(aperture[1][1] == 0xab, "origin protection");
    u8 read[2];
    check(!ops->rows(out.ctx, 0, &pair, read, sizeof(read)) && read[0] == 8 &&
          read[1] == 213, "logical DRAW indices");
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = WIDTH; x < PITCH; ++x)
            check(aperture[y][x] == 0xab, "physical padding");
    external_scanout = 1;
    check(!be->child_defaults() && !external_scanout && !origin && !remapped &&
          !shadow[2][0] && legacy_writes == 16 && color_writes == 256, "OF child state");
    for (unsigned i = 0; i < 256; ++i) check(scan_index[i] == i, "OF identity CLUT");
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < PITCH; ++x) {
            if (x < WIDTH) check(!saved[y*WIDTH+x], "OF child saved");
            check(aperture[y][x] == (y < 2 || x >= WIDTH ? 0xab : 0), "OF child aperture");
        }
    be->native_release(out.ctx);
    of_fb_unbind();
    check(!used, "released pages");

    d.protected_rows = 0;
    kmemset(aperture, 0xab, sizeof(aperture));
    check(!of_fb_bind(&d) &&
          !ops->bind_screen(be->native_provider, 0, &mode, &out), "unprotected bind");
    const struct gfx2_rect first = {0, 0, 1, 1};
    check(!ops->rows(out.ctx, 1, &first, span, WIDTH) &&
          !ops->present(out.ctx, &first) && aperture[0][0] == 17 &&
          aperture[0][1] == 0 && aperture[1][0] == 0, "first DRAW pixel");
    be->native_release(out.ctx);
    of_fb_unbind();
    check(!used, "released unprotected pages");

    d.height = 4;
    d.protected_rows = 2;
    kmemset(aperture, 0xab, sizeof(aperture));
    check(!of_fb_bind(&d) && be->mode_count == 2, "OF half mode");
    struct gfx2_surf scan = {.fmt = GFX2_FMT_INDEX8, .pool = GFX2_POOL_SYSMEM,
        .state = GFX2_ST_IDLE, .kva = pixels[0], .pitch = sizeof(pixels[0]),
        .bytes = sizeof(pixels)};
    for (unsigned y = 0; y < d.height; y++)
        for (unsigned x = 0; x < WIDTH; x++)
            pixels[y][x] = 1 + y * WIDTH + x;
    for (unsigned scale = 2; scale; scale--) {
        mode.id = scale;
        mode.w = scan.w = WIDTH / scale;
        mode.h = scan.h = d.height / scale;
        check(!be->v2->mode_set(be->v2->ctx, 0, 1, &mode, &scan) &&
              gfx_current_height == (int)mode.h, "OF mode switch");
        for (unsigned y = 0; y < d.height; y++)
            for (unsigned x = 0; x < PITCH; x++) {
                u8 want = y < 2 || x >= WIDTH ? 0xab : pixels[y / scale][x / scale];
                check(aperture[y][x] == want, "OF scaled aperture");
            }
    }
    of_fb_unbind();

    d.width = OF_FB_HALF_MIN_W;
    d.protected_rows = 0;
    check(!of_fb_bind(&d) && be->mode_count == 2, "OF centered mode");
    kmemset(aperture, 0xab, sizeof(aperture));
    mode.id = 2;
    mode.w = scan.w = OF_FB_HALF_MIN_W;
    mode.h = scan.h = OF_FB_HALF_MIN_H;
    check(!be->v2->mode_set(be->v2->ctx, 0, 1, &mode, &scan), "OF centered switch");
    for (unsigned y = 0; y < d.height; y++)
        for (unsigned x = 0; x < PITCH; x++) {
            u8 want = x >= d.width ? 0xab : y == 0 || y == 3 ? 0 : pixels[y - 1][x];
            check(aperture[y][x] == want, "OF centered aperture");
        }
    of_fb_unbind();
    passed();
}
