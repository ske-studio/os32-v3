#include <string.h>
#include "tilemap_internal.h"
#include "libos32asset.h"

TilemapState _tilemap;

int tilemap_init(KernelAPI *api, GX *g, GXSurface *dst)
{
    int i;
    if (!api || !g || !dst) return -1;

    memset(&_tilemap, 0, sizeof(_tilemap));
    _tilemap.kapi = api;
    _tilemap.g = g;
    _tilemap.dst = dst;

    /* メモリ確保 */
    _tilemap.tiles = (TileDef *)api->mem_alloc(sizeof(TileDef) * MAX_TILES);
    _tilemap.bg_planes = (BGPlane *)api->mem_alloc(sizeof(BGPlane) * BG_COUNT);

    if (!_tilemap.tiles || !_tilemap.bg_planes) {
        tilemap_shutdown();
        api->kprintf(ATTR_RED, "tilemap_init: Out of memory\r\n");
        return -1;
    }

    memset(_tilemap.tiles, 0, sizeof(TileDef) * MAX_TILES);
    memset(_tilemap.bg_planes, 0, sizeof(BGPlane) * BG_COUNT);

    /* 初期状態: BG0のみ表示、他は非表示 */
    _tilemap.bg_planes[0].visible = 1;
    for (i = 1; i < BG_COUNT; i++) {
        _tilemap.bg_planes[i].visible = 0;
    }

    _tilemap.origin_x = 0;
    _tilemap.origin_y = 0;
    return 0;
}

void tilemap_shutdown(void)
{
    if (!_tilemap.kapi) return;

    if (_tilemap.tiles) {
        _tilemap.kapi->mem_free(_tilemap.tiles);
    }
    if (_tilemap.bg_planes) {
        _tilemap.kapi->mem_free(_tilemap.bg_planes);
    }

    memset(&_tilemap, 0, sizeof(_tilemap));
}

void tilemap_define(int id, const u8 *data_4bpp)
{
    if (!_tilemap.tiles || id < 0 || id >= MAX_TILES || !data_4bpp) return;
    TileDef *t = &_tilemap.tiles[id];
    memcpy(t->packed, data_4bpp, TILE_TOTAL_SZ);
    int has_transparent = 0, has_opaque = 0;
    for (int i = 0; i < TILE_TOTAL_SZ; i++) {
        u8 pair = t->packed[i];
        if (!(pair & 15) || !(pair >> 4)) has_transparent = 1;
        if (pair) has_opaque = 1;
    }

    /* 不透明度の自動判定 */
    if (!has_opaque) {
        t->opacity = TILE_TRANSPARENT; /* 全部色0 */
    } else if (!has_transparent) {
        t->opacity = TILE_OPAQUE;      /* 全部色あり */
    } else {
        t->opacity = TILE_PARTIAL;     /* 混在 */
    }
}

int tilemap_load(const char *path, int start_id)
{
    int fd, file_sz, tile_count, i;
    u8 buf[128]; /* 1タイル分の4bppデータ */
    int bytes_read;

    if (!_tilemap.kapi || !path || start_id < 0) return -1;

    fd = _tilemap.kapi->sys_open(path, O_RDONLY);
    if (fd < 0) return -1;

    /* ファイルサイズを取得: sys_lseek(SEEK_END) は新しい位置を返す */
    file_sz = _tilemap.kapi->sys_lseek(fd, 0, SEEK_END);
    _tilemap.kapi->sys_lseek(fd, 0, SEEK_SET);

    if (file_sz <= 0) {
        _tilemap.kapi->sys_close(fd);
        return -1;
    }

    tile_count = file_sz / 128;
    if (start_id + tile_count > MAX_TILES) {
        tile_count = MAX_TILES - start_id;
    }

    for (i = 0; i < tile_count; i++) {
        bytes_read = _tilemap.kapi->sys_read(fd, buf, 128);
        if (bytes_read < 128) break;
        tilemap_define(start_id + i, buf);
    }

    _tilemap.kapi->sys_close(fd);
    return i;
}

/* asset経由タイルセットロード (キャッシュ対応)
 * 戻り値: ロードしたタイル数、失敗時 -1
 * アセットハンドルは呼び出し側で管理 (解放はasset_release)
 */
int tilemap_load_asset(asset_handle_t h, int start_id)
{
    const u8 *raw;
    u32 file_sz;
    int tile_count, i;

    if (!_tilemap.kapi || start_id < 0) return -1;
    if (h < 0) return -1;

    /* アセットがREADYか確認 */
    if (asset_state(h) != ASSET_STATE_READY) return -1;

    raw = (const u8 *)asset_data(h);
    file_sz = asset_size(h);
    if (!raw || file_sz == 0) return -1;

    tile_count = (int)(file_sz / 128);
    if (start_id + tile_count > MAX_TILES) {
        tile_count = MAX_TILES - start_id;
    }

    for (i = 0; i < tile_count; i++) {
        tilemap_define(start_id + i, raw + i * 128);
    }

    return i;
}

void tilemap_set_origin(int ox, int oy)
{
    /* バイト境界(8の倍数)に揃える */
    _tilemap.origin_x = ox & ~7;
    _tilemap.origin_y = oy;
}

void tilemap_set_palette(const u8 pal[16][3])
{
    GXSurface *screen;
    unsigned long rgb[16];
    if (!pal || !_tilemap.g || gfx2_draw_screen(_tilemap.g, &screen) ||
        screen != _tilemap.dst) return;
    for (int i = 0; i < 16; i++)
        rgb[i] = (pal[i][0] * 17ul << 16) | (pal[i][1] * 17ul << 8) | pal[i][2] * 17ul;
    gfx2_draw_palette(_tilemap.g, 0, 16, rgb);
}
