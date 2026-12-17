/* GX keyed copy against an independent INDEX8 reference, including subrects. */
#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include "os32_gfx2_draw.h"
#include "rt/testresult.h"

static KernelAPI *kapi;
static GX *g;
static GXSurface *screen;
static int run_test(const char *label, int size, int pattern, int dx, int dy, int w);
static int run_benchmark(int size, int pattern);

/* ---- メイン ---- */
int main(int argc, char **argv, KernelAPI *api)
{
    int seconds = diag_option(api, &argc, argv, DIAG_SECONDS, DIAG_NONE);
    if (seconds <= 0) return 1;
    int total_fail = 0;

    kapi = api;
    api->kprintf(ATTR_WHITE, "=== GX keyed copy Test ===\r\n\r\n");

    GFX2_SessionInfo si;
    u32 sid;
    int a, n;
    if (gfx2_draw_enter(0, &g)) return 1;
    n = api->gfx2_adapter_count();
    for (a = 0; a < n; a++)
        if (!api->gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &sid)) break;
    if (a >= n || api->gfx2_session_info(a, &si) || gfx2_draw_screen(g, &screen)) {
        gfx2_draw_close(g);
        return 1;
    }
    if (si.display_fmt != GFX2_FMT_PLANAR4) {
        gfx2_draw_close(g);
        return os32_test_summary_skip(api, "blit_test", "packed framebuffer (planar test)");
    }

    /* ---- 正確性テスト ---- */
    api->kprintf(ATTR_CYAN, "[Correctness Tests]\r\n");

    /* 16x16 テスト */
    total_fail += run_test("16x16 transparent",  16, 0, 100, 100, 16);
    total_fail += run_test("16x16 opaque",       16, 1, 100, 100, 16);
    total_fail += run_test("16x16 checker",      16, 2, 100, 100, 16);

    /* 32x32 テスト (32bit パスを通る) */
    total_fail += run_test("32x32 transparent",  32, 0, 100, 100, 32);
    total_fail += run_test("32x32 opaque",       32, 1, 100, 100, 32);
    total_fail += run_test("32x32 checker",      32, 2, 100, 100, 32);

    /* 境界テスト: バイト境界位置 */
    total_fail += run_test("16x16 at (0,0)",     16, 2,   0,   0, 16);
    total_fail += run_test("16x16 at (624,384)", 16, 2, 624, 384, 16);
    total_fail += run_test("32x32 at (0,0)",     32, 2,   0,   0, 32);
    total_fail += run_test("32x32 at (608,368)", 32, 2, 608, 368, 32);

    total_fail += run_test("src_rect 16x16 from 32x32", 32, 2, 200, 200, 16);

    /* ---- 結果サマリー ---- */
    api->kprintf(ATTR_WHITE, "\r\n");
    if (total_fail == 0) {
        api->kprintf(ATTR_GREEN, "All correctness tests PASSED.\r\n\r\n");
    } else {
        api->kprintf(ATTR_RED, "FAILED: %d mismatches total.\r\n\r\n", total_fail);
    }

    /* ---- ベンチマーク ---- */
    api->kprintf(ATTR_CYAN, "[Benchmark (ticks, lower=better)]\r\n");
    total_fail += run_benchmark(16, 1);  /* 全不透明 */
    total_fail += run_benchmark(16, 2);  /* 市松模様 */
    total_fail += run_benchmark(32, 1);
    total_fail += run_benchmark(32, 2);

    /* クリーンアップ */
    gfx2_draw_fill(screen, (GXRect){0, 0, 640, 400}, (GXColor){GX_COLOR_INDEX, 0});
    if (gfx2_draw_present(g, NULL)) total_fail++;
    if (gfx2_draw_close(g)) total_fail++;

    api->kprintf(ATTR_WHITE, "\r\nDone. Press any key.\r\n");
    diag_wait_key(api, seconds);
    return os32_test_summary(api, "blit_test", total_fail ? 0 : 1, 1);
}

static int setup_surface(GXSurface **src, int size, int pattern)
{
    u8 pixels[32 * 32];
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
            pixels[y * size + x] = pattern == 1 || (pattern == 2 && ((x ^ y) & 1)) ? 7 : 0;
    if (gfx2_draw_create(g, size, size, GFX2_FMT_INDEX8, GX_USAGE_CPU, src)) return 1;
    return gfx2_draw_put(*src, (GXRect){0, 0, size, size}, pixels, size);
}

static int run_test(const char *label, int size, int pattern, int dx, int dy, int w)
{
    GXSurface *src = NULL;
    GXRect area = {dx, dy, size, size};
    GXColor key = {GX_COLOR_INDEX, 0};
    u8 pixels[32 * 32];
    int mismatch = setup_surface(&src, size, pattern) ||
        gfx2_draw_fill(screen, area, (GXColor){GX_COLOR_INDEX, 1}) ||
        gfx2_draw_copy(screen, (GXRect){dx, dy, w, w}, src, (GXRect){0, 0, w, w}, &key) ||
        gfx2_draw_present(g, &area) || gfx2_draw_get(screen, area, pixels, size);
    if (!mismatch) {
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++) {
                int opaque = pattern == 1 || (pattern == 2 && (x + y) % 2);
                u8 expected = x < w && y < w && opaque ? 7 : 1;
                if (pixels[y * size + x] != expected) mismatch++;
            }
    }
    if (src && gfx2_draw_free(src)) mismatch++;
    kapi->kprintf(mismatch ? ATTR_RED : ATTR_GREEN, "  %s ... %s\r\n", label, mismatch ? "FAIL" : "OK");
    return mismatch;
}

static int run_benchmark(int size, int pattern)
{
    GXSurface *src = NULL;
    GXColor key = {GX_COLOR_INDEX, 0};
    GXRect dst = {100, 100, size, size}, area = {0, 0, size, size};
    int iterations = size == 16 ? 1000 : 200;
    int rc = setup_surface(&src, size, pattern);
    if (!rc) rc = gfx2_draw_flush(g);
    u32 start = kapi->get_tick();
    for (int i = 0; !rc && i < iterations; i++)
        rc = gfx2_draw_copy(screen, dst, src, area, &key);
    if (!rc) rc = gfx2_draw_flush(g);
    kapi->kprintf(ATTR_WHITE, "  Bench %dx%d pat=%d x%d: GX=%lu rc=%d\r\n",
                  size, size, pattern, iterations, kapi->get_tick() - start, rc);
    if (src && gfx2_draw_free(src)) return 1;
    return rc != 0;
}
