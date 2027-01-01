/* ======================================================================== */
/*  GFX_DEMO200.C — libos32gfx2 200ラインモード統合テスト                    */
/*                                                                          */
/*  gfx_demo.c の200ラインモード版。スプライトとキャンバス転送で         */
/*  640x200モードの描画性能を検証する。                                     */
/* ======================================================================== */

#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include "libos32gfx2.h"

static GX *g;
static GXSurface *screen;
#define INDEX(c) ((GXColor){GX_COLOR_INDEX, (c)})

#define SPRINTF_MAX 64
extern int sprintf(char *str, const char *format, ...);

/* ======== テスト環境の定数 (200ラインモード用) ======== */
#define STAGE_W    320
#define STAGE_H    160
#define STAGE_X    ((640 - STAGE_W) / 2)
#define STAGE_Y    ((200 - STAGE_H) / 2)

#define SPRITE_SIZE 16
#define N_ENTITIES  8

/* ======== 簡易乱数 ======== */
static unsigned long _seed = 1234567UL;
static int rnd(int max)
{
    _seed = _seed * 1103515245UL + 12345UL;
    return (int)((_seed >> 16) % (unsigned long)max);
}

/* ======== デモエンティティ定義 ======== */
typedef struct {
    int x, y;
    int dx, dy;
    GXSprite *spr;
} Entity;

static Entity entities[N_ENTITIES];

/* ======== テストアセットの生成 ======== */
static int build_assets(u32 fmt)
{
    static const u8 colors[] = {9, 10, 12, 14, 11, 13, 9, 10};
    int i;

    for (i = 0; i < N_ENTITIES; i++) {
        GXSurface *surf;
        if (gfx2_draw_create(g, SPRITE_SIZE, SPRITE_SIZE, fmt, GX_USAGE_CPU, &surf)) return 1;
        u8 color = colors[i % 8];
        int rc = gfx2_draw_fill(surf, (GXRect){0, 0, 16, 16}, INDEX(color)) ||
                 gfx2_draw_fill(surf, (GXRect){0, 0, 16, 1}, INDEX(15)) ||
                 gfx2_draw_fill(surf, (GXRect){0, 15, 16, 1}, INDEX(15)) ||
                 gfx2_draw_fill(surf, (GXRect){0, 0, 1, 16}, INDEX(15)) ||
                 gfx2_draw_fill(surf, (GXRect){15, 0, 1, 16}, INDEX(15)) ||
                 gfx2_draw_fill(surf, (GXRect){4, 7, 8, 1}, INDEX(15)) ||
                 gfx2_draw_fill(surf, (GXRect){7, 4, 1, 8}, INDEX(15)) ||
                 gfx2_draw_sprite_create(g, surf, INDEX(0), &entities[i].spr);
        if (gfx2_draw_free(surf) || rc) return 1;
    }
    return 0;
}

/* ======== シーン構築 ======== */
static int setup_scene(void)
{
    int i;

    if (gfx2_draw_fill(screen, (GXRect){0, 0, 640, 200}, INDEX(0))) return 1;

    /* ステージ枠 */
    if (gfx2_draw_fill(screen, (GXRect){STAGE_X - 1, STAGE_Y - 1, STAGE_W + 2, 1}, INDEX(7))) return 1;
    if (gfx2_draw_fill(screen, (GXRect){STAGE_X - 1, STAGE_Y + STAGE_H, STAGE_W + 2, 1}, INDEX(7))) return 1;
    if (gfx2_draw_fill(screen, (GXRect){STAGE_X - 1, STAGE_Y - 1, 1, STAGE_H + 2}, INDEX(7))) return 1;
    if (gfx2_draw_fill(screen, (GXRect){STAGE_X + STAGE_W, STAGE_Y - 1, 1, STAGE_H + 2}, INDEX(7))) return 1;
    if (gfx2_draw_kcg_utf8(screen, STAGE_X, 2, "640x200 Mode - Sprite Test", 1, INDEX(14), &INDEX(0)) < 0) return 1;

    /* 初回のVRAM転送 */
    if (gfx2_draw_present_200(g, screen)) return 1;

    /* エンティティ初期化 */
    for (i = 0; i < N_ENTITIES; i++) {
        entities[i].x = STAGE_X + rnd(STAGE_W - SPRITE_SIZE);
        entities[i].y = STAGE_Y + rnd(STAGE_H - SPRITE_SIZE);
        entities[i].dx = (rnd(2) ? 2 : -2);
        entities[i].dy = (rnd(2) ? 2 : -2);

        if (gfx2_draw_sprite_save(screen, entities[i].x, entities[i].y, entities[i].spr)) return 1;
    }
    return 0;
}

/* ======== メインループ ======== */
int main(int argc, char **argv, KernelAPI *api)
{
    int seconds = diag_option(api, &argc, argv, DIAG_SECONDS, DIAG_NONE);
    if (seconds <= 0) return 1;
    int fps, fps_frames;
    u32 last_tick, fps_tick;
    char fps_buf[SPRINTF_MAX];


    /* 200ラインモードで初期化 */
    int status = 1;
    if (gfx2_draw_enter_200(&g, &screen)) return 1;
    api->kcg_init();
    u32 a, ag, sid, gen;
    GFX2_SurfaceDesc canvas;
    if (gfx2_draw_ident(g, screen, &a, &ag, &sid, &gen) ||
        api->gfx2_surface_desc(sid, &canvas) || build_assets(canvas.fmt)) goto done;
    if (setup_scene()) goto done;

    fps = 0;
    fps_frames = 0;
    last_tick = api->get_tick();
    fps_tick = last_tick;

    u32 last = api->get_tick();
    for (;;) {
        int i;
        int ch;

        /* ESCキーで終了 */
        while ((ch = api->kbd_trygetchar()) >= 0) {
            last = api->get_tick();
            if (ch == 0x1B) { status = 0; goto done; }
        }

        if (diag_expired(api, last, seconds)) { status = 0; goto done; }

        /* 背景復旧 */
        for (i = 0; i < N_ENTITIES; i++) {
            if (gfx2_draw_sprite_restore(screen, entities[i].x, entities[i].y, entities[i].spr)) goto done;
        }

        /* 座標更新 */
        for (i = 0; i < N_ENTITIES; i++) {
            entities[i].x += entities[i].dx;
            entities[i].y += entities[i].dy;
            if (entities[i].x <= STAGE_X || entities[i].x >= STAGE_X + STAGE_W - SPRITE_SIZE) entities[i].dx = -entities[i].dx;
            if (entities[i].y <= STAGE_Y || entities[i].y >= STAGE_Y + STAGE_H - SPRITE_SIZE) entities[i].dy = -entities[i].dy;
        }

        /* 背景退避 */
        for (i = 0; i < N_ENTITIES; i++) {
            if (gfx2_draw_sprite_save(screen, entities[i].x, entities[i].y, entities[i].spr)) goto done;
        }

        /* スプライト描画 */
        for (i = 0; i < N_ENTITIES; i++) {
            if (gfx2_draw_sprite_put(screen, entities[i].x, entities[i].y, entities[i].spr)) goto done;
        }

        /* キャンバス転送 */
        if (gfx2_draw_present_200(g, screen)) goto done;

        fps_frames++;
        u32 now = api->get_tick();
        u32 elapsed = now - fps_tick;
        if (elapsed >= OS32_TICK_HZ) {
            fps = (fps_frames * OS32_TICK_HZ + elapsed / 2) / elapsed;
            fps_frames = 0;
            fps_tick = now;

            /* FPS表示 */
            if (gfx2_draw_fill(screen, (GXRect){STAGE_X, STAGE_H + STAGE_Y + 4, 100, 12}, INDEX(0))) goto done;
            sprintf(fps_buf, "FPS: %d", fps);
            if (gfx2_draw_kcg_utf8(screen, STAGE_X, STAGE_H + STAGE_Y + 4, fps_buf, 1, INDEX(10), &INDEX(0)) < 0) goto done;
            if (gfx2_draw_present_200(g, screen)) goto done;
        }

        /* フレーム待機 */
        while (api->get_tick() == last_tick) {
            api->sys_halt();
        }
        last_tick = api->get_tick();
    }

done:
    api->kprintf(ATTR_WHITE, "[DBG] goto done reached\r\n");
    for (int i = 0; i < N_ENTITIES; i++)
        if (entities[i].spr && gfx2_draw_sprite_free(entities[i].spr)) status = 1;
    if (gfx2_draw_free(screen)) status = 1;
    if (gfx2_draw_close(g)) status = 1;
    api->kprintf(ATTR_WHITE, "[DBG] gfx2_draw_close done\r\n");
    api->tvram_clear();
    api->kprintf(ATTR_WHITE, "[DBG] tvram_clear done\r\n");
    api->kprintf(ATTR_WHITE, "[DBG] returning from main\r\n");
    return status;
}
