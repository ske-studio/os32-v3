#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define main imgview_main
#include "userland/cmds/imgview.c"
#undef main

static int direct, copies, colors, scenario, closed, palettes, rows, presents, keys;
static unsigned char data[768 + 17 * 5];
static int length, pos;

int gfx2_draw_enter(unsigned long mode, GX **g)
{
    assert(mode == 0);
    *g = (GX *)&data;
    return scenario == -1;
}

int gfx2_draw_screen_info(GX *g, int *w, int *h, unsigned long *count)
{
    *w = 5;
    *h = 17;
    *count = direct ? 0 : colors;
    return 0;
}

int gfx2_draw_screen(GX *g, GXSurface **s)
{
    *s = (GXSurface *)g;
    return 0;
}

int gfx2_draw_create(GX *g, int w, int h, u32 fmt, u32 usage, GXSurface **s)
{
    assert(direct && w == 5 && h == 1 && fmt == GFX2_FMT_INDEX8);
    *s = (GXSurface *)&rows;
    return scenario == -4;
}

int gfx2_draw_copy(GXSurface *dst, GXRect dr, GXSurface *src, GXRect sr, const GXColor *key)
{
    assert(direct && dst == (GXSurface *)&data && src == (GXSurface *)&rows && !key);
    assert(!sr.x && !sr.y && sr.w == 5 && sr.h == 1);
    assert(!dr.x && dr.y == copies && dr.w == 5 && dr.h == 1 && rows == copies+1);
    copies++;
    return 0;
}

int gx_index_colors(GX *g, u32 first, u32 n, const u32 *rgb)
{
    assert(direct && g == (GX *)&data && !rows && first == 16 && n == 240);
    for (int i = 0; i < n; i++) assert(rgb[i] == ((first+i)<<16 | 0x3456));
    palettes++;
    return 0;
}

int gfx2_draw_palette(GX *g, unsigned long first, unsigned long n, const unsigned long *rgb)
{
    assert(!direct && !rows);
    if (colors == 256) assert(first == 16 && n == 240);
    else if (!palettes) assert(first == 1 && n == 6);
    else assert(first == 8 && n == 8);
    for (int i = 0; i < n; i++)
        assert(rgb[i] == ((first + i) << 16 | 0x3456));
    palettes++;
    return 0;
}

int gfx2_draw_put(GXSurface *s, GXRect r, const void *pixels, unsigned long pitch)
{
    assert(s == (direct ? (GXSurface *)&rows : (GXSurface *)&data));
    assert(palettes == (colors == 256 ? 1 : 2));
    assert(!r.x && r.y == (direct ? 0 : rows) && r.w == 5 && r.h == 1 && pitch == 5);
    assert(!memcmp(pixels, data + 3 * colors + 5 * rows, 5));
    rows++;
    return scenario == -2;
}

int gfx2_draw_present(GX *g, const GXRect *r)
{
    assert(rows == (presents ? 17 : 16));
    assert(!r->x && r->w == 5 && r->y == presents * 16 && r->y + r->h == rows);
    presents++;
    return 0;
}

int gfx2_draw_close(GX *g) { closed++; return 0; }
static int key(void) { assert(!closed && presents == 2); return ++keys == 1 ? 32 : 27; }
static u32 tick(void) { return 0; }
static i32 request(const char *req, u32 len)
{
    fwrite(req, 1, len, stderr);
    return scenario == 0 ? OS32_ERR_HOSTDOWN : 1;
}
static i32 status(i32 h, u32 *code, u32 *size)
{
    *code = scenario < 0 ? 200 : scenario;
    *size = length;
    return 0;
}
static i32 receive(i32 h, void *buf, u32 cap)
{
    u32 n = length - pos;
    if (n > 11) n = 11;
    if (n > cap) n = cap;
    memcpy(buf, data + pos, n);
    pos += n;
    return n;
}
static i32 finish(i32 h) { return 0; }
static KernelAPI api = {
    .sys_isatty = redirected,
    .get_tick = tick, .host_open = request, .host_status = status,
    .host_read = receive, .host_close = finish, .kbd_getkey = key,
};
KernelAPI *kapi = &api;

int main(int argc, char **argv)
{
    colors = atoi(argv[1]);
    direct = !colors;
    if (direct) colors = 256;
    scenario = atoi(argv[2]);
    for (int i = 0; i < colors; i++) {
        data[length++] = i;
        data[length++] = 0x34;
        data[length++] = 0x56;
    }
    for (int i = 0; i < 85; i++) data[length++] = (colors == 16 ? 8 : 16) + i % 8;
    if (scenario == -3) length -= 5;  /* one row short */
    int rc = imgview_main(argc - 2, argv + 2, kapi);
    assert(closed == (scenario != -1));
    assert(keys == (scenario == 200 ? 2 : 0));
    if (scenario == 200) assert(rows == 17 && presents == 2 && copies == (direct ? 17 : 0));
    if (scenario == -3) assert(rows == 16);
    else if (scenario != 200 && scenario != -2) assert(!palettes && !rows);
    return rc;
}
