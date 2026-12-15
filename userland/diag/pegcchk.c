/* ======================================================================== */
/*  PEGCCHK.C — PEGC 640x480 の出入りを画面を見ずに確かめる (実機・NP21/W)   */
/*                                                                          */
/*  Usage: pegcchk [秒数]                                                    */
/*    秒数  480 ラインに留まる時間 (既定 3、1〜30)                           */
/*                                                                          */
/*  票 docs/tasks/realhw/TASK_PEGC480_REALHW.md §5 (C)。シリアル (rshell) から */
/*  走らせ、結果を**テキストで**出す:                                         */
/*    1. バックエンドが PEGC か (active adapter の driver) */
/*    2. gfx2_draw_enter で 640x480 へ (カーネルの pegc_init — 実機 ROM と同じ列)、   */
/*       テスト画 (枠・縦線 x=0/1/320/638/639・16 ラインごとの横線・対角線)を */
/*       描いて present、指定秒数待つ                                         */
/*    3. gfx2_draw_close で CUI へ。診断像ではカーネルが 2 行出す:                          */
/*         [pegc] enter 09a8=.. msk= dsp= lcd= clk= ext= 800l= fifo_to= vs_to= */
/*         [pegc] exit  09a8=.. ...                                          */
/*       (480 ラインへ入った直後と戻った後の 09A8h・09A0h の読み、GDC の FIFO */
/*        と VSYNC の待ちの打ち切り数。backend_pegc.c pegc_diag_take)         */
/*    4. 戻った後の INT 18h AH=31h は続けて `v86 -g` を走らせて R 31h の行で */
/*       見る (v86_* を呼ぶと app.conf の宣言が `cui` になり、gfx2_draw_enter を呼ぶ  */
/*       このプログラムの `gfx` と両立しない — check_manifests.py (旧版 7862924cb7de))。     */
/*    5. 最後に "pegcchk done" — ここまで出れば応答は続いている。             */
/* ======================================================================== */
#include "os32api.h"
#include <stdio.h>
#include <string.h>
#include "os32_gfx2_draw.h"

#define PEGCCHK_W       640
#define PEGCCHK_H       480
#define PEGCCHK_GRID    16      /* 横線の間隔 (テキスト 1 行 = 16 ラスタ) */
#define TICKS_PER_SEC   100

static void draw_pattern(u8 *fb, int pitch);

/* main() はファイルの最初の関数 (sdk/crt/crt0.asm の入口、CLAUDE.md)。 */
int main(int argc, char **argv, KernelAPI *api)
{
    GX *g;
    GXSurface *screen;
    GFX2_AdapterInfo info;
    GFX2_HeadInfo head;
    static u8 pixels[PEGCCHK_W * PEGCCHK_H];
    int secs = 3, i, drawn = 0;
    int in_w, in_h;
    u32 t0;

    for (i = 1; i < argc; i++) {
        if (argv[i][0] >= '0' && argv[i][0] <= '9') {
            const char *p = argv[i];
            secs = 0;
            while (*p >= '0' && *p <= '9') secs = secs * 10 + (*p++ - '0');
        } else {
            printf("Usage: pegcchk [seconds] (alias and sync logs require a diagnostic image)\n");
            return 1;
        }
    }
    if (secs < 1) secs = 1;
    if (secs > 30) secs = 30;

    int a, n;
    if (gfx2_draw_enter(0, &g)) return 1;
    n = api->gfx2_adapter_count();
    for (a = 0; a < n; a++)
        if (!api->gfx2_adapter_info(a, &info) && (info.flags & GFX2_AF_ACTIVE)) break;
    if (a >= n) {
        gfx2_draw_close(g);
        return 1;
    }
    if (strcmp(info.driver, "pegc")) {
        if (gfx2_draw_close(g)) return 1;
        printf("pegcchk: SKIP backend is %s, not pegc (gfxmode pegc, then reset)\n", info.driver);
        return 2;
    }

    printf("pegcchk: entering 640x480 for %d s\n", secs);
    if (api->gfx2_head_info(a, 0, &head) || gfx2_draw_screen(g, &screen)) {
        gfx2_draw_close(g);
        return 1;
    }
    in_w = head.w;
    in_h = head.h;
    if (in_w >= PEGCCHK_W && in_h >= PEGCCHK_H) {
        draw_pattern(pixels, PEGCCHK_W);
        GXRect r = {0, 0, PEGCCHK_W, PEGCCHK_H};
        drawn = !gfx2_draw_put(screen, r, pixels, PEGCCHK_W) && !gfx2_draw_present(g, &r);
    }
    t0 = api->get_tick();
    while (api->get_tick() - t0 < (u32)secs * TICKS_PER_SEC) api->sys_halt();
    if (gfx2_draw_close(g)) return 1;

    printf("R mode     : %dx%d while in (expect 640x480), pattern %s\n",
           in_w, in_h, drawn ? "drawn" : "NOT drawn");
    printf("R back     : CUI after %lu ticks\n",
           (unsigned long)(api->get_tick() - t0));

    printf("pegcchk done\n");
    return drawn ? 0 : 1;
}

static void hline(u8 *fb, int pitch, int y, u8 c)
{
    int x;
    for (x = 0; x < PEGCCHK_W; x++) fb[y * pitch + x] = c;
}

static void vline(u8 *fb, int pitch, int x, u8 c)
{
    int y;
    for (y = 0; y < PEGCCHK_H; y++) fb[y * pitch + x] = c;
}

/* 枠と縦線は「画面全体が一様にずれるか (同期) / 下へ行くほどずれるか
 * (1 行の読み出し幅)」を写真で分けるためのもの (票 §3 段 0 のテスト画)。 */
static void draw_pattern(u8 *fb, int pitch)
{
    int y;
    for (y = 0; y < PEGCCHK_H; y++) {
        int x;
        for (x = 0; x < PEGCCHK_W; x++) fb[y * pitch + x] = 0;
    }
    for (y = 0; y < PEGCCHK_H; y += PEGCCHK_GRID) hline(fb, pitch, y, 8);
    hline(fb, pitch, 0, 15);
    hline(fb, pitch, PEGCCHK_H - 1, 15);
    vline(fb, pitch, 0, 15);
    vline(fb, pitch, 1, 12);
    vline(fb, pitch, PEGCCHK_W / 2, 10);
    vline(fb, pitch, PEGCCHK_W - 2, 12);
    vline(fb, pitch, PEGCCHK_W - 1, 15);
    for (y = 0; y < PEGCCHK_H; y++) fb[y * pitch + y] = 14;
}
