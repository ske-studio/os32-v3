/* ======================================================================== */
/*  OS32 サードパーティアプリの最小例                                        */
/*                                                                          */
/*  OS32 SDK だけでビルドする。OS のソースツリーは一切参照しない。            */
/*      tar xzf os32-sdk-39.tar.gz                                          */
/*      make OS32_SDK=$(pwd)/os32-sdk-39                                    */
/* ======================================================================== */
#include "os32api.h"
#include "os32_gfx2_draw.h"

/* main() はソース中の最初の関数でなければならない (crt0 が先頭へ飛ぶ) */
int main(int argc, char **argv, KernelAPI *api)
{
    int i, result = 1;
    u32 start;
    (void)argc; (void)argv;

    api->kprintf(KLOG_ATTR, "hello3p: start\n");

    GX *g;
    GXSurface *screen;
    if (gfx2_draw_enter(0, &g)) return 1;
    if (gfx2_draw_screen(g, &screen)) goto close;
    api->kprintf(KLOG_ATTR, "hello3p: gfx ready\n");

    if (gfx2_draw_fill(screen, (GXRect){0, 0, 640, 480}, (GXColor){GX_COLOR_INDEX, 0}))
        goto close;
    for (i = 0; i < 16; i++) {
        if (gfx2_draw_fill(screen, (GXRect){40 + i * 34, 160, 30, 80},
                           (GXColor){GX_COLOR_INDEX, i})) goto close;
    }
    if (gfx2_draw_present(g, NULL)) goto close;
    api->kprintf(KLOG_ATTR, "hello3p: presented\n");

    /* 5 秒表示を保持 (ジフィ 100Hz) */
    start = api->get_tick();
    while ((u32)(api->get_tick() - start) < 500) {
        /* 保持 */
    }
    result = 0;
close:
    if (gfx2_draw_close(g)) result = 1;
    if (result) return result;
    api->kprintf(KLOG_ATTR, "hello3p: done\n");
    return 0;
}
