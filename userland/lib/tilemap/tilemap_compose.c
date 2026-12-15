#include <string.h>
#include "tilemap_internal.h"

#define MAP_W (TILEMAP_COLS * TILE_W)
#define MAP_H (TILEMAP_ROWS * TILE_H)

void tilemap_set_clip(int x, int y, int w, int h)
{
    _tilemap.clip = (GXRect){x, y, w, h};
}

void tilemap_force_redraw(void)
{
    if (!_tilemap.bg_planes) return;
    for (int i = 0; i < BG_COUNT; i++)
        memset(_tilemap.bg_planes[i].dirty, 1, sizeof(_tilemap.bg_planes[i].dirty));
}

static int wrap(int pos, int size)
{
    pos %= size;
    return pos < 0 ? pos + size : pos;
}

/* 画面上の 1〜2 タイル分を、宛先の画素形式に依存しない色別マスクにする。 */
static void draw_block(GXRect r, int front_first)
{
    u8 mask[16][TILE_H][4] = {0};
    u8 covered[TILE_H][4] = {0};
    unsigned used = 0;

    for (int layer = 0; layer < BG_COUNT; layer++) {
        BGPlane *bg = &_tilemap.bg_planes[front_first ? BG_COUNT - 1 - layer : layer];
        if (!bg->visible) continue;
        for (int y = 0; y < r.h; y++) {
            int my = wrap(r.y + y - _tilemap.origin_y + bg->scroll_y, MAP_H);
            for (int x = 0; x < r.w; x++) {
                u8 bit = 0x80 >> (x & 7);
                if (front_first && (covered[y][x / 8] & bit)) continue;
                int mx = wrap(r.x + x - _tilemap.origin_x + bg->scroll_x, MAP_W);
                u16 attr = bg->map[my / TILE_H][mx / TILE_W];
                TileDef *tile = &_tilemap.tiles[TILEMAP_ID(attr)];
                if (tile->opacity == TILE_TRANSPARENT) continue;
                int tx = mx % TILE_W, ty = my % TILE_H;
                if (TILEMAP_HFLIP(attr)) tx = TILE_W - 1 - tx;
                if (TILEMAP_VFLIP(attr)) ty = TILE_H - 1 - ty;
                u8 pair = tile->packed[(ty * TILE_W + tx) / 2];
                int color = tx & 1 ? pair & 15 : pair >> 4;
                if (!color) continue;
                mask[color][y][x / 8] |= bit;
                covered[y][x / 8] |= bit;
                used |= 1u << color;
            }
        }
        for (int i = 1; i < 16; i++) {
            if (!(used & (1u << i))) continue;
            gfx2_draw_mono(_tilemap.dst, r, mask[i], 4, (GXColor){GX_COLOR_INDEX, i}, NULL);
        }
        memset(mask, 0, sizeof(mask));
        used = 0;
    }
}

static GXRect view(void)
{
    GXRect r = {_tilemap.origin_x, _tilemap.origin_y, MAP_W, MAP_H};
    GXRect c = _tilemap.clip;
    if (c.w > 0 && c.h > 0) {
        if (c.x > r.x) { r.w -= c.x - r.x; r.x = c.x; }
        if (c.y > r.y) { r.h -= c.y - r.y; r.y = c.y; }
        if (c.x + c.w < r.x + r.w) r.w = c.x + c.w - r.x;
        if (c.y + c.h < r.y + r.h) r.h = c.y + c.h - r.y;
    }
    return r;
}

/* 部分スクロールされたブロックは最大 3 列 × 2 行の変更を拾う。 */
static int dirty(GXRect r)
{
    for (int i = 0; i < BG_COUNT; i++) {
        BGPlane *bg = &_tilemap.bg_planes[i];
        int x = wrap(r.x - _tilemap.origin_x + bg->scroll_x, MAP_W);
        int y = wrap(r.y - _tilemap.origin_y + bg->scroll_y, MAP_H);
        for (int row = y / TILE_H; row <= (y + r.h - 1) / TILE_H; row++)
            for (int col = x / TILE_W; col <= (x + r.w - 1) / TILE_W; col++)
                if (bg->dirty[row % TILEMAP_ROWS][col % TILEMAP_COLS]) return 1;
    }
    return 0;
}

static void compose(int step, int front_first, GXRect kept)
{
    if (!_tilemap.bg_planes) return;
    GXRect v = view();
    for (int y = 0; y < v.h; y += TILE_H) {
        for (int x = 0; x < v.w; x += step) {
            GXRect r = {v.x + x, v.y + y, step, TILE_H};
            if (v.w - x < step) r.w = v.w - x;
            if (v.h - y < TILE_H) r.h = v.h - y;
            if (r.x < kept.x || r.y < kept.y || r.x + r.w > kept.x + kept.w ||
                r.y + r.h > kept.y + kept.h || dirty(r))
                draw_block(r, front_first);
        }
    }
    for (int i = 0; i < BG_COUNT; i++)
        memset(_tilemap.bg_planes[i].dirty, 0, sizeof(_tilemap.bg_planes[i].dirty));
    tilemap_scroll_sync();
}

void tilemap_compose_btf(void)
{
    compose(TILE_W, 0, _tilemap.scroll_changed ? (GXRect){0} : view());
}

void tilemap_compose_btf_fast(void)
{
    compose(2 * TILE_W, 0, _tilemap.scroll_changed ? (GXRect){0} : view());
}

void tilemap_compose_ftb(void)
{
    compose(TILE_W, 1, _tilemap.scroll_changed ? (GXRect){0} : view());
}

/* 可視層が同じだけ動くときだけ、共通部分を面内で移動する。 */
void tilemap_compose_scroll(void)
{
    if (!_tilemap.bg_planes) return;
    GXRect v = view();
    int dx = 0, dy = 0, found = 0;
    for (int i = 0; i < BG_COUNT; i++) {
        BGPlane *bg = &_tilemap.bg_planes[i];
        if (!bg->visible) continue;
        int x = wrap(bg->scroll_x - _tilemap.prev_scroll_x[i] + MAP_W / 2, MAP_W) - MAP_W / 2;
        int y = wrap(bg->scroll_y - _tilemap.prev_scroll_y[i] + MAP_H / 2, MAP_H) - MAP_H / 2;
        if (found && (dx != x || dy != y)) {
            tilemap_compose_btf();
            return;
        }
        dx = x;
        dy = y;
        found = 1;
    }
    GXRect dst = v;
    if (dx < 0) { dst.x -= dx; dst.w += dx; } else dst.w -= dx;
    if (dy < 0) { dst.y -= dy; dst.h += dy; } else dst.h -= dy;
    GXRect src = {dst.x + dx, dst.y + dy, dst.w, dst.h};
    if ((dx || dy) && (dst.w <= 0 || dst.h <= 0 ||
        gfx2_draw_copy(_tilemap.dst, dst, _tilemap.dst, src, NULL)))
        dst = (GXRect){0};
    compose(TILE_W, 0, dst);
}

void tilemap_present(void)
{
    GXSurface *screen;
    if (!_tilemap.g) return;
    if (!gfx2_draw_screen(_tilemap.g, &screen) && screen == _tilemap.dst)
        gfx2_draw_present(_tilemap.g, NULL);
    else
        gfx2_draw_flush(_tilemap.g);
}
