/* ======================================================================== */
/*  ROTATE_TEST.C — gfx_blit_rotated 視覚テスト                             */
/*                                                                          */
/*  32x32 の矢印スプライトを画面中央で回転させ、                            */
/*  8.8固定小数点精度の回転品質・クロッピング・FPS を検証する。              */
/*  任意キーで終了。                                                        */
/* ======================================================================== */

#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include "libos32gfx2.h"

static GX *g;
static GXSurface *screen;
#define INDEX(c) ((GXColor){GX_COLOR_INDEX, (c)})

extern int sprintf(char *str, const char *format, ...);

static KernelAPI *kapi;

/* ビューポート定義 */
#define VP_X  80
#define VP_Y  24
#define VP_W  480
#define VP_H  336

/* スプライトサイズ */
#define SPR_SZ  32
typedef struct { int w, h; u8 pixels[SPR_SZ * SPR_SZ]; } Pattern;
static Pattern surf = {.w=SPR_SZ, .h=SPR_SZ};
static u8 bgbuf[SPR_SZ * SPR_SZ];

static void surf_pixel(Pattern *s, int x, int y, u8 color)
{
    if (x >= 0 && x < s->w && y >= 0 && y < s->h) s->pixels[y * s->w + x] = color;
}

static void pattern_arrow(Pattern *s)
{
    int x, y, w;
    int mid = s->w / 2;
    int half = s->h / 2;

    /* 軸部分 (白=15): 中央に5px幅の縦棒 */
    for (y = half - 2; y < s->h - 2; y++) {
        for (x = mid - 2; x <= mid + 2; x++) {
            surf_pixel(s, x, y, 15);
        }
    }

    /* 三角形の先端 (赤=2): 上にいくほど狭くなる */
    for (y = 2; y <= half; y++) {
        w = y;
        for (x = mid - w; x <= mid + w; x++) {
            if (x >= 0 && x < s->w) {
                surf_pixel(s, x, y, 2);
            }
        }
    }
}

/* カラフルなストライプ背景 */
static int draw_background(void)
{
    int y, ci;
    static const u8 stripe_colors[] = {
        1, 2, 3, 4, 5, 6, 9, 10, 11, 12, 13, 14
    };
    int num_colors = sizeof(stripe_colors) / sizeof(stripe_colors[0]);

    for (y = VP_Y; y < VP_Y + VP_H; y++) {
        ci = ((y - VP_Y) / 8) % num_colors;
        if (gfx2_draw_fill(screen, (GXRect){VP_X, y, VP_W, 1}, INDEX(stripe_colors[ci]))) return 1;
    }

    /* 中央に大きなグレー矩形 (透過がよく見える目印) */
    if (gfx2_draw_fill(screen, (GXRect){VP_X + VP_W / 2 - 40, VP_Y + VP_H / 2 - 40, 80, 80}, INDEX(8))) return 1;
    return 0;
}

/* FPSバー表示 */
static int draw_fps(int fps)
{
    int bw;
    u8 c;
    char buf[16];

    if (gfx2_draw_fill(screen, (GXRect){VP_X, VP_Y + VP_H + 4, VP_W, 12}, INDEX(0))) return 1;
    bw = fps * 5;
    if (bw > VP_W) bw = VP_W;
    if (bw > 0) {
        c = (fps >= 55) ? 10 : (fps >= 30) ? 14 : 12;
        if (gfx2_draw_fill(screen, (GXRect){VP_X, VP_Y + VP_H + 4, bw, 8}, INDEX(c))) return 1;
    }

    /* 目盛り */
    if (gfx2_draw_fill(screen, (GXRect){VP_X + 150, VP_Y + VP_H + 4, 1, 8}, INDEX(8))) return 1;
    if (gfx2_draw_fill(screen, (GXRect){VP_X + 300, VP_Y + VP_H + 4, 1, 8}, INDEX(7))) return 1;

    sprintf(buf, "%d fps", fps);
    if (gfx2_draw_kcg_utf8(screen, VP_X + VP_W + 4, VP_Y + VP_H + 4, buf, 1, INDEX(15), &INDEX(0)) < 0) return 1;
    return 0;
}

/* ======================================================================== */
/*  メイン                                                                  */
/* ======================================================================== */

int main(int argc, char **argv, KernelAPI *api)
{
    int seconds = diag_option(api, &argc, argv, DIAG_SECONDS, DIAG_NONE);
    if (seconds <= 0) return 1;
    u32 last_tick, fps_tick;
    int fps, fps_frames;
    int angle;
    int spr_x, spr_y;

    kapi = api;
    api->kprintf(ATTR_WHITE,
        "rotate_test: 8.8fp rotation test (any key to exit)\r\n");

    int status = 1;
    if (gfx2_draw_enter(0, &g)) return 1;
    if (gfx2_draw_screen(g, &screen)) goto done;
    api->kcg_init();

    /* スプライト生成 */
    GXSurface *arrow = NULL;
    pattern_arrow(&surf);
    if (gfx2_draw_create(g, SPR_SZ, SPR_SZ, GFX2_FMT_INDEX8, GX_USAGE_CPU, &arrow)) goto done;
    if (gfx2_draw_put(arrow, (GXRect){0, 0, SPR_SZ, SPR_SZ}, surf.pixels, SPR_SZ)) goto done;

    /* スプライト描画中心 (ビューポート中央) */
    spr_x = VP_X + VP_W / 2;
    spr_y = VP_Y + VP_H / 2;

    /* 画面初期化 */
    if (gfx2_draw_fill(screen, (GXRect){0, 0, 640, 400}, INDEX(0))) goto done;
    if (gfx2_draw_fill(screen, (GXRect){VP_X - 1, VP_Y - 1, VP_W + 2, 1}, INDEX(7))) goto done;
    if (gfx2_draw_fill(screen, (GXRect){VP_X - 1, VP_Y + VP_H, VP_W + 2, 1}, INDEX(7))) goto done;
    if (gfx2_draw_fill(screen, (GXRect){VP_X - 1, VP_Y - 1, 1, VP_H + 2}, INDEX(7))) goto done;
    if (gfx2_draw_fill(screen, (GXRect){VP_X + VP_W, VP_Y - 1, 1, VP_H + 2}, INDEX(7))) goto done;
    if (draw_background()) goto done;
    if (gfx2_draw_kcg_utf8(screen, VP_X, VP_Y - 16,
                  "gfx_blit_rotated 8.8fp Test", 1, INDEX(15), &INDEX(0)) < 0) goto done;

    /* 初回描画 */
    GXRect bounds = {spr_x - SPR_SZ / 2, spr_y - SPR_SZ / 2, SPR_SZ, SPR_SZ};
    angle = 0;
    if (gfx2_draw_get(screen, bounds, bgbuf, SPR_SZ)) goto done;
    if (gfx2_draw_rotated(screen, spr_x, spr_y, arrow, angle)) goto done;
    if (gfx2_draw_present(g, NULL)) goto done;

    last_tick = api->get_tick();
    fps_tick = last_tick;
    fps = 0;
    fps_frames = 0;

    /* リモート実行時の残留キー入力(改行など)をクリア */
    while (api->kbd_trygetchar() != -1) { /* flush */ }

    /* メインループ */
    u32 last = api->get_tick();
    while (1) {
        if (api->kbd_trygetchar() >= 0 || diag_expired(api, last, seconds)) break;

        /* 背景復元 */
        if (gfx2_draw_put(screen, bounds, bgbuf, SPR_SZ)) goto done;

        /* 角度更新 */
        angle = (angle + 1) & 511;

        /* 背景退避 (座標固定なので毎フレーム同じだが、パターン統一のため) */
        if (gfx2_draw_get(screen, bounds, bgbuf, SPR_SZ)) goto done;

        /* 回転描画 */
        if (gfx2_draw_rotated(screen, spr_x, spr_y, arrow, angle)) goto done;

        fps_frames++;

        /* FPS 計測 (1秒ごと) */
        if (api->get_tick() - fps_tick >= 100) {
            fps = fps_frames;
            fps_frames = 0;
            fps_tick = api->get_tick();
            if (draw_fps(fps)) goto done;
        }

        if (gfx2_draw_present(g, NULL)) goto done;

        /* 100Hz 同期 */
        while (api->get_tick() == last_tick) {
            api->sys_halt();
        }
        last_tick = api->get_tick();
    }

    if (gfx2_draw_fill(screen, (GXRect){0, 0, 640, 400}, INDEX(0))) goto done;
    if (gfx2_draw_present(g, NULL)) goto done;
    status = 0;
done:
    if (gfx2_draw_close(g)) status = 1;
    api->kprintf(ATTR_WHITE, "rotate_test exited.\r\n");
    return status;
}
