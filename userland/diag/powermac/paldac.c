/* PowerMac palette acceptance only. Big-endian header, RGB triples, INDEX8 rows. */
#include "os32api.h"
#include "../../lib/rt/diag_wait.h"
#include "os32_gfx2_draw.h"

static int read_bytes(KernelAPI *api, int fd, unsigned char *p, unsigned size)
{
    while (size) {
        int n = api->sys_read(fd, p, size);
        if (n <= 0) return 1;
        p += n;
        size -= n;
    }
    return 0;
}

static unsigned be16(const unsigned char *p)
{
    return (p[0] << 8) | p[1];
}

static int display(KernelAPI *api, int fd)
{
    unsigned char header[6], row[800];
    unsigned long colors[240];
    if (read_bytes(api, fd, header, sizeof header)) return 1;
    unsigned w = be16(header), h = be16(header + 2), count = be16(header + 4);
    if (!w || w > sizeof row || !h || h > 600 || !count || count > 240) return 1;
    if (read_bytes(api, fd, row, 3 * count)) return 1;
    for (unsigned i = 0; i < count; ++i) {
        unsigned char *p = row + 3 * i;
        colors[i] = ((unsigned long)p[0] << 16) | (p[1] << 8) | p[2];
    }

    GX *g;
    GXSurface *draw;
    int rc = gfx2_draw_enter(0, &g);
    if (rc) return rc;
    rc = diag_index8(g);
    if (!rc) rc = gfx2_draw_palette(g, 16, count, colors);
    if (!rc) rc = gfx2_draw_screen(g, &draw);
    for (unsigned y = 0; !rc && y < h; ++y) {
        rc = read_bytes(api, fd, row, w);
        if (!rc) rc = gfx2_draw_put(draw, (GXRect){0, y, w, 1}, row, w);
        if (!rc && ((y + 1) % 16 == 0 || y + 1 == h))
            rc = gfx2_draw_present(g, NULL);
    }
    if (!rc && diag_wait(api, DIAG_SECONDS, api->kbd_trygetkey, 27) < 0) rc = 1;
    int close_rc = gfx2_draw_close(g);
    return rc ? rc : close_rc;
}

int main(int argc, char **argv, KernelAPI *api)
{
    if (argc != 2) return 1;
    int fd = api->sys_open(argv[1], KAPI_O_RDONLY);
    if (fd < 0) return 1;
    int rc = display(api, fd);
    api->sys_close(fd);
    return rc;
}
