/* ======================================================================== */
/*  GFX200_TEST.C — 640x200 ラインモード動作検証テストプログラム             */
/*                                                                          */
/*  GFX 200ラインモード (gfx2_draw_enter_200) の基本動作を検証する。               */
/*  矩形描画・ライン描画・テキスト描画を行い、VRAM転送をテストする。         */
/* ======================================================================== */

#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include "libos32gfx2.h"

static int seconds;

static GX *g;
static GXSurface *screen;
#define INDEX(c) ((GXColor){GX_COLOR_INDEX, (c)})

static KernelAPI *api;

/* Pyxel 16色パレット */
static const u8 pal16[16][3] = {
    { 0,  0,  0}, { 2,  3,  3}, { 7,  2,  3}, { 0,  7,  3},
    { 5,  4,  2}, { 5,  5,  2}, {12, 12,  9}, {15, 15, 15},
    {15,  0,  0}, {15,  7,  0}, {15, 15,  0}, { 0, 15,  0},
    { 0, 15, 15}, { 5,  5, 15}, {15,  0, 15}, {15,  8,  8}
};

/* ======================================================================== */
/*  カラーバーテスト: 16色のカラーバーを描画                                 */
/* ======================================================================== */
static int test_color_bars(void)
{
    int i;
    int bar_w = 640 / 16;  /* 各バー 40px */

    for (i = 0; i < 16; i++) {
        if (gfx2_draw_fill(screen, (GXRect){i * bar_w, 0, bar_w, 50}, INDEX((u8)i))) return 1;
    }
    return 0;
}

/* ======================================================================== */
/*  矩形・ライン描画テスト                                                  */
/* ======================================================================== */
static int test_primitives(void)
{
    int i;

    /* 外枠 */
    if (gfx2_draw_fill(screen, (GXRect){0, 0, 640, 1}, INDEX(7))) return 1;
    if (gfx2_draw_fill(screen, (GXRect){0, 199, 640, 1}, INDEX(7))) return 1;
    if (gfx2_draw_fill(screen, (GXRect){0, 0, 1, 200}, INDEX(7))) return 1;
    if (gfx2_draw_fill(screen, (GXRect){639, 0, 1, 200}, INDEX(7))) return 1;

    /* 矩形 */
    if (gfx2_draw_fill(screen, (GXRect){10, 60, 100, 60}, INDEX(8))) return 1;   /* 赤 */
    if (gfx2_draw_fill(screen, (GXRect){120, 60, 100, 60}, INDEX(11))) return 1;  /* 緑 */
    if (gfx2_draw_fill(screen, (GXRect){230, 60, 100, 60}, INDEX(12))) return 1;  /* 水色 */
    if (gfx2_draw_fill(screen, (GXRect){340, 60, 100, 60}, INDEX(10))) return 1;  /* 黄 */
    if (gfx2_draw_fill(screen, (GXRect){450, 60, 100, 60}, INDEX(13))) return 1;  /* 青 */
    if (gfx2_draw_fill(screen, (GXRect){560, 60, 70, 60}, INDEX(14))) return 1;   /* 紫 */

    /* 斜めライン */
    for (i = 0; i < 10; i++) {
        if (gfx2_draw_line(screen, 0, 130 + i * 7, 639, 130 + i * 3, INDEX(1 + i % 15))) return 1;
    }
    return 0;
}

/* ======================================================================== */
/*  テキスト描画テスト                                                      */
/* ======================================================================== */
static int test_text(void)
{
    if (gfx2_draw_kcg_utf8(screen, 10, 180, "640x200 LINE MODE TEST", 1, INDEX(7), &INDEX(0)) < 0) return 1;
    if (gfx2_draw_kcg_utf8(screen, 400, 180, "Press any key...", 1, INDEX(6), &INDEX(0)) < 0) return 1;
    return 0;
}

/* ======================================================================== */
/*  FPSベンチマーク: 全画面dirty rect転送を繰り返す                         */
/* ======================================================================== */
static int test_fps_benchmark(void)
{
    u32 start_tick, elapsed;
    int frames, fps;
    int x, dx;
    int running;

    start_tick = api->get_tick();
    frames = 0;
    fps = 0;
    x = 0;
    dx = 4;
    running = 1;

    /* 背景をクリア */
    if (gfx2_draw_fill(screen, (GXRect){0, 0, 640, 200}, INDEX(0))) return 1;

    u32 last = api->get_tick();
    while (running) {
        int key;

        /* 背景 */
        if (gfx2_draw_fill(screen, (GXRect){0, 0, 640, 200}, INDEX(1))) return 1;

        /* 移動するバー */
        if (gfx2_draw_fill(screen, (GXRect){x, 30, 80, 140}, INDEX(10))) return 1;

        x += dx;
        if (x + 80 >= 640 || x <= 0) dx = -dx;

        /* FPS表示 */
        {
            char buf[32];


            buf[0] = 'F'; buf[1] = 'P'; buf[2] = 'S';
            buf[3] = ':'; buf[4] = ' ';
            /* 簡易数値変換 */
            if (fps >= 100) {
                buf[5] = '0' + (fps / 100);
                buf[6] = '0' + ((fps / 10) % 10);
                buf[7] = '0' + (fps % 10);
                buf[8] = '\0';
            } else if (fps >= 10) {
                buf[5] = '0' + (fps / 10);
                buf[6] = '0' + (fps % 10);
                buf[7] = '\0';
            } else {
                buf[5] = '0' + fps;
                buf[6] = '\0';
            }
            if (gfx2_draw_kcg_utf8(screen, 10, 5, buf, 2, INDEX(7), &INDEX(1)) < 0) return 1;
        }

        /* キャンバス転送 */
        int rc = gfx2_draw_present_200(g, screen);
        if (rc) return rc;

        frames++;

        /* FPS計測 (1秒 = 100 ticks) */
        elapsed = api->get_tick() - start_tick;
        if (elapsed >= 100) {
            fps = frames;
            frames = 0;
            start_tick = api->get_tick();
        }

        /* キー入力チェック */
        key = api->kbd_trygetchar();
        if (key >= 0) running = 0;
        else if (diag_expired(api, last, seconds)) return 1;
    }
    return 0;
}

/* ======================================================================== */
/*  メイン                                                                  */
/* ======================================================================== */
int __cdecl main(int argc, char **argv, KernelAPI *kapi)
{
    seconds = diag_option(kapi, &argc, argv, DIAG_SECONDS, DIAG_NONE);
    if (seconds <= 0) return 1;
    int i;

    api = kapi;

    /* === フェーズ1: 200ラインモード基本表示テスト === */
    api->kprintf(ATTR_WHITE, "=== GFX 200-line mode test ===\r\n");
    api->kprintf(ATTR_WHITE, "Initializing 640x200 mode...\r\n");

    /* 200ラインモードで初期化 */
    if (gfx2_draw_enter_200(&g, &screen)) return 1;
    api->kprintf(ATTR_GREEN, "Canvas: 640x200\r\n");
    api->kcg_init();
    u32 rgb[16];
    for (i = 0; i < 16; i++)
        rgb[i] = (pal16[i][0] * 17 << 16) | (pal16[i][1] * 17 << 8) | pal16[i][2] * 17;
    int rc = gfx2_draw_palette(g, 0, 16, rgb);
    if (rc) goto done;

    /* テスト描画 */
    if (gfx2_draw_fill(screen, (GXRect){0, 0, 640, 200}, INDEX(0))) { rc = 1; goto done; }
    if (test_color_bars()) { rc = 1; goto done; }
    if (test_primitives()) { rc = 1; goto done; }
    if (test_text()) { rc = 1; goto done; }

    /* VRAM転送 */
    if ((rc = gfx2_draw_present_200(g, screen))) goto done;

    /* キー待ち */
    if (diag_wait_key(api, seconds) < 0) { rc = 1; goto done; }

    /* === フェーズ2: FPSベンチマーク === */
    rc = test_fps_benchmark();

done:
    if (gfx2_draw_free(screen) && !rc) rc = 1;
    if (gfx2_draw_close(g) && !rc) rc = 1;
    api->tvram_clear();

    if (rc) { api->kprintf(ATTR_RED, "GFX 200-line mode test incomplete (%d)\r\n", rc); return 1; }
    api->kprintf(ATTR_GREEN, "GFX 200-line mode test completed.\r\n");
    return 0;
}
