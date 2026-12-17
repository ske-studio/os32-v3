/*
 * blit_test2.c — gfx_blit_transparent 映像テスト
 *
 * カラフルな背景の上で、透明色付きタイルが複数バウンスする。
 * 透過合成が正しく動作していれば、タイルの透明部分から
 * 背景のストライプが見えるはず。
 *
 * FPSカウンタ付き。任意キーで終了。
 */

#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include "libos32gfx2.h"

static GX *g;
static GXSurface *screen;
#define INDEX(c) ((GXColor){GX_COLOR_INDEX, (c)})

extern int sprintf(char *str, const char *format, ...);

static KernelAPI *kapi;

/* ---- ビューポート定義 ---- */
#define VP_X  80
#define VP_Y  24
#define VP_W  480
#define VP_H  336

/* ---- タイル数 ---- */
#define NUM_TILES 6

typedef struct { int w, h; u8 pixels[32 * 32]; } Pattern;
typedef struct {
    Pattern surf;
    int x, y, vx, vy, old_x, old_y;
    GXSprite *sprite;
} TileObj;
static TileObj tiles[NUM_TILES];

static void surf_pixel(Pattern *s, int x, int y, u8 color)
{
    if (x >= 0 && x < s->w && y >= 0 && y < s->h) s->pixels[y * s->w + x] = color;
}

/* ==== タイルパターン生成 ==== */

/* 枠線のみ (内部は透明) */
static void pattern_frame(Pattern *s, u8 color)
{
    int x, y;
    for (x = 0; x < s->w; x++) {
        surf_pixel(s, x, 0, color);
        surf_pixel(s, x, 1, color);
        surf_pixel(s, x, s->h - 1, color);
        surf_pixel(s, x, s->h - 2, color);
    }
    for (y = 2; y < s->h - 2; y++) {
        surf_pixel(s, 0, y, color);
        surf_pixel(s, 1, y, color);
        surf_pixel(s, s->w - 1, y, color);
        surf_pixel(s, s->w - 2, y, color);
    }
}

/* 十字 (中央に太い十字、他は透明) */
static void pattern_cross(Pattern *s, u8 color)
{
    int i, cx, cy;
    cx = s->w / 2;
    cy = s->h / 2;
    for (i = 0; i < s->w; i++) {
        surf_pixel(s, i, cy - 1, color);
        surf_pixel(s, i, cy, color);
        surf_pixel(s, i, cy + 1, color);
    }
    for (i = 0; i < s->h; i++) {
        surf_pixel(s, cx - 1, i, color);
        surf_pixel(s, cx, i, color);
        surf_pixel(s, cx + 1, i, color);
    }
}

/* 市松模様 (4x4ブロック) */
static void pattern_checker(Pattern *s, u8 color, int block)
{
    int x, y;
    for (y = 0; y < s->h; y++) {
        for (x = 0; x < s->w; x++) {
            if (((x / block) + (y / block)) & 1)
                surf_pixel(s, x, y, color);
        }
    }
}

/* 斜めストライプ */
static void pattern_diagonal(Pattern *s, u8 color)
{
    int x, y;
    for (y = 0; y < s->h; y++) {
        for (x = 0; x < s->w; x++) {
            if ((x + y) % 6 < 3)
                surf_pixel(s, x, y, color);
        }
    }
}

/* 塗りつぶし丸 (近似) */
static void pattern_circle(Pattern *s, u8 color)
{
    int x, y, cx, cy, r, dx, dy;
    cx = s->w / 2;
    cy = s->h / 2;
    r = (s->w < s->h ? s->w : s->h) / 2 - 1;
    for (y = 0; y < s->h; y++) {
        for (x = 0; x < s->w; x++) {
            dx = x - cx;
            dy = y - cy;
            if (dx * dx + dy * dy <= r * r)
                surf_pixel(s, x, y, color);
        }
    }
}

/* ベタ塗りダイヤ */
static void pattern_diamond(Pattern *s, u8 color)
{
    int x, y, cx, cy, r;
    cx = s->w / 2;
    cy = s->h / 2;
    r = (s->w < s->h ? s->w : s->h) / 2 - 1;
    for (y = 0; y < s->h; y++) {
        for (x = 0; x < s->w; x++) {
            int dx = x - cx;
            int dy = y - cy;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dx + dy <= r)
                surf_pixel(s, x, y, color);
        }
    }
}

/* ---- 背景描画 (カラフルな横ストライプ + 矩形) ---- */
static int draw_background(void)
{
    int y;
    static const u8 stripe_colors[] = {1, 2, 3, 4, 5, 6, 9, 10, 11, 12, 13, 14};
    int num_colors = sizeof(stripe_colors) / sizeof(stripe_colors[0]);

    /* ビューポート内をストライプで塗る */
    for (y = VP_Y; y < VP_Y + VP_H; y++) {
        int ci = ((y - VP_Y) / 8) % num_colors;
        if (gfx2_draw_fill(screen, (GXRect){VP_X, y, VP_W, 1}, INDEX(stripe_colors[ci]))) return 1;
    }

    /* 中央に大きな白矩形 (透過がよく見える目印) */
    if (gfx2_draw_fill(screen, (GXRect){VP_X + VP_W / 2 - 40, VP_Y + VP_H / 2 - 40, 80, 80}, INDEX(15))) return 1;

    /* 角に小さな色付き矩形 */
    if (gfx2_draw_fill(screen, (GXRect){VP_X + 8, VP_Y + 8, 32, 32}, INDEX(7))) return 1;
    if (gfx2_draw_fill(screen, (GXRect){VP_X + VP_W - 40, VP_Y + 8, 32, 32}, INDEX(10))) return 1;
    if (gfx2_draw_fill(screen, (GXRect){VP_X + 8, VP_Y + VP_H - 40, 32, 32}, INDEX(12))) return 1;
    if (gfx2_draw_fill(screen, (GXRect){VP_X + VP_W - 40, VP_Y + VP_H - 40, 32, 32}, INDEX(14))) return 1;
    return 0;
}

/* ---- FPSバー描画 ---- */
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

    /* FPS数値 */
    sprintf(buf, "%d fps", fps);
    if (gfx2_draw_kcg_utf8(screen, VP_X + VP_W + 4, VP_Y + VP_H + 4, buf, 1, INDEX(15), &INDEX(0)) < 0) return 1;
    return 0;
}

/* ---- メイン ---- */
int main(int argc, char **argv, KernelAPI *api)
{
    int seconds = diag_option(api, &argc, argv, DIAG_SECONDS, DIAG_NONE);
    if (seconds <= 0) return 1;
    u32 last_tick, fps_tick;
    int fps, fps_frames;
    int i;

    kapi = api;
    api->kprintf(ATTR_WHITE, "blit_test2: visual transparency test (any key to exit)\r\n");

    int status = 1;
    if (gfx2_draw_enter(0, &g)) return 1;
    if (gfx2_draw_screen(g, &screen)) goto done;
    api->kcg_init();

    /* ---- タイル生成 ---- */
    /* 0: 16x16 枠線 (白) */
    tiles[0].surf.w = tiles[0].surf.h = 16;
    pattern_frame(&tiles[0].surf, 15);

    /* 1: 16x16 十字 (赤) */
    tiles[1].surf.w = tiles[1].surf.h = 16;
    pattern_cross(&tiles[1].surf, 4);

    /* 2: 16x16 丸 (シアン) */
    tiles[2].surf.w = tiles[2].surf.h = 16;
    pattern_circle(&tiles[2].surf, 3);

    /* 3: 32x32 市松模様 (緑) */
    tiles[3].surf.w = tiles[3].surf.h = 32;
    pattern_checker(&tiles[3].surf, 2, 4);

    /* 4: 32x32 斜めストライプ (マゼンタ) */
    tiles[4].surf.w = tiles[4].surf.h = 32;
    pattern_diagonal(&tiles[4].surf, 5);

    /* 5: 32x32 ダイヤモンド (黄) */
    tiles[5].surf.w = tiles[5].surf.h = 32;
    pattern_diamond(&tiles[5].surf, 14);

    /* ---- 初期位置・速度 ---- */
    tiles[0].x = VP_X + 16;  tiles[0].y = VP_Y + 16;
    tiles[0].vx = 2;  tiles[0].vy = 1;

    tiles[1].x = VP_X + 80;  tiles[1].y = VP_Y + 80;
    tiles[1].vx = -1; tiles[1].vy = 2;

    tiles[2].x = VP_X + 200; tiles[2].y = VP_Y + 40;
    tiles[2].vx = 2;  tiles[2].vy = -2;

    tiles[3].x = VP_X + 120; tiles[3].y = VP_Y + 200;
    tiles[3].vx = -2; tiles[3].vy = 1;

    tiles[4].x = VP_X + 300; tiles[4].y = VP_Y + 100;
    tiles[4].vx = 1;  tiles[4].vy = -1;

    tiles[5].x = VP_X + 400; tiles[5].y = VP_Y + 250;
    tiles[5].vx = -1; tiles[5].vy = -2;

    for (i = 0; i < NUM_TILES; i++) {
        Pattern *s = &tiles[i].surf;
        GXSurface *image;
        if (gfx2_draw_create(g, s->w, s->h, GFX2_FMT_INDEX8, GX_USAGE_CPU, &image)) goto done;
        int rc = gfx2_draw_put(image, (GXRect){0, 0, s->w, s->h}, s->pixels, s->w);
        if (!rc) rc = gfx2_draw_sprite_create(g, image, INDEX(0), &tiles[i].sprite);
        if (gfx2_draw_free(image) || rc) goto done;
        /* 8ピクセル境界にアライン (バイト境界高速パスに入るため) */
        tiles[i].x &= ~7;
        tiles[i].old_x = tiles[i].x;
        tiles[i].old_y = tiles[i].y;
    }

    /* ---- 初期描画 ---- */
    if (gfx2_draw_fill(screen, (GXRect){0, 0, 640, 400}, INDEX(0))) goto done;

    /* ビューポート枠線 */
    if (gfx2_draw_fill(screen, (GXRect){VP_X - 1, VP_Y - 1, VP_W + 2, 1}, INDEX(7))) goto done;
    if (gfx2_draw_fill(screen, (GXRect){VP_X - 1, VP_Y + VP_H, VP_W + 2, 1}, INDEX(7))) goto done;
    if (gfx2_draw_fill(screen, (GXRect){VP_X - 1, VP_Y - 1, 1, VP_H + 2}, INDEX(7))) goto done;
    if (gfx2_draw_fill(screen, (GXRect){VP_X + VP_W, VP_Y - 1, 1, VP_H + 2}, INDEX(7))) goto done;

    /* 背景 */
    if (draw_background()) goto done;

    /* タイトル */
    if (gfx2_draw_kcg_utf8(screen, VP_X, VP_Y - 16, "gfx_blit_transparent Visual Test", 1, INDEX(15), &INDEX(0)) < 0) goto done;

    /* 初回の背景退避 + 描画 */
    for (i = 0; i < NUM_TILES; i++) {
        if (gfx2_draw_sprite_save(screen, tiles[i].x, tiles[i].y, tiles[i].sprite)) goto done;
    }
    for (i = 0; i < NUM_TILES; i++) {
        if (gfx2_draw_sprite_put(screen, tiles[i].x, tiles[i].y, tiles[i].sprite)) goto done;
    }

    if (gfx2_draw_present(g, NULL)) goto done;

    last_tick = api->get_tick();
    fps_tick = last_tick;
    fps = 0;
    fps_frames = 0;

    /* ---- メインループ ---- */
    u32 last = api->get_tick();
    while (1) {
        if (api->kbd_trygetchar() >= 0 || diag_expired(api, last, seconds)) break;

        /* Phase 1: 旧位置の背景を書き戻す (逆順) */
        for (i = NUM_TILES - 1; i >= 0; i--) {
            if (gfx2_draw_sprite_restore(screen, tiles[i].old_x, tiles[i].old_y, tiles[i].sprite)) goto done;
        }

        /* Phase 2: 座標更新 + バウンス */
        for (i = 0; i < NUM_TILES; i++) {
            int w = tiles[i].surf.w;
            int h = tiles[i].surf.h;

            tiles[i].x += tiles[i].vx * 8;  /* 8px単位で移動(バイト境界) */
            tiles[i].y += tiles[i].vy;

            if (tiles[i].x <= VP_X) {
                tiles[i].x = VP_X;
                tiles[i].vx = -tiles[i].vx;
            } else if (tiles[i].x + w >= VP_X + VP_W) {
                tiles[i].x = ((VP_X + VP_W - w) & ~7);
                tiles[i].vx = -tiles[i].vx;
            }

            if (tiles[i].y <= VP_Y) {
                tiles[i].y = VP_Y;
                tiles[i].vy = -tiles[i].vy;
            } else if (tiles[i].y + h >= VP_Y + VP_H) {
                tiles[i].y = VP_Y + VP_H - h;
                tiles[i].vy = -tiles[i].vy;
            }

            /* バイト境界にアライン */
            tiles[i].x &= ~7;
        }

        /* Phase 3: 新位置の背景を退避 */
        for (i = 0; i < NUM_TILES; i++) {
            if (gfx2_draw_sprite_save(screen, tiles[i].x, tiles[i].y, tiles[i].sprite)) goto done;
        }

        /* Phase 4: 描画 (gfx_blit_transparent) */
        for (i = 0; i < NUM_TILES; i++) {
            if (gfx2_draw_sprite_put(screen, tiles[i].x, tiles[i].y, tiles[i].sprite)) goto done;
        }

        for (i = 0; i < NUM_TILES; i++) {
            tiles[i].old_x = tiles[i].x;
            tiles[i].old_y = tiles[i].y;
        }

        fps_frames++;

        /* FPS計測 (1秒ごと) */
        if (api->get_tick() - fps_tick >= 100) {
            fps = fps_frames;
            fps_frames = 0;
            fps_tick = api->get_tick();
            if (draw_fps(fps)) goto done;
        }

        if (gfx2_draw_present(g, NULL)) goto done;

        /* 100Hz同期 */
        while (api->get_tick() == last_tick) {
            api->sys_halt();
        }
        last_tick = api->get_tick();
    }

    if (gfx2_draw_fill(screen, (GXRect){0, 0, 640, 400}, INDEX(0))) goto done;
    if (gfx2_draw_present(g, NULL)) goto done;
    status = 0;
done:
    for (i = 0; i < NUM_TILES; i++)
        if (tiles[i].sprite && gfx2_draw_sprite_free(tiles[i].sprite)) status = 1;
    if (gfx2_draw_close(g)) status = 1;
    api->kprintf(ATTR_WHITE, "blit_test2 exited.\r\n");
    return status;
}
