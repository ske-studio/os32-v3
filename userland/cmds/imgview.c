#include "os32api.h"
#include "msg/os32_msg.h"
#include "msg_imgview.h"
#include "os32_gfx2_draw.h"
#include "libos32host.h"
#include <stdio.h>

/* Internal GX palette, local to this display owner. */
int gx_index_colors(GX *, u32, u32, const u32 *);

enum { MAX_SIDE = 2048, BAND = 16 };

struct View {
    GX *g;
    GXSurface *screen, *indexed;
    int w, h, y, x;
    unsigned long colors, offset;
    /* Palette writes complete before the first row arrives. */
    union {
        unsigned long palette[256];
        u8 row[MAX_SIDE];
    };
};

static struct View view;

static int set_palette(struct View *v)
{
    if (v->indexed)
        return gx_index_colors(v->g, 16, 240, v->palette + 16);
    if (v->colors == 256)
        return gfx2_draw_palette(v->g, 16, 240, v->palette + 16);
    return gfx2_draw_palette(v->g, 1, 6, v->palette + 1) ||
           gfx2_draw_palette(v->g, 8, 8, v->palette + 8);
}

static int display(void *ud, const u8 *buf, u32 n)
{
    struct View *v = ud;
    while (n && v->offset < 3 * v->colors) {
        unsigned long *rgb = &v->palette[v->offset / 3];
        *rgb = (*rgb << 8) | *buf++;
        n--;
        if (++v->offset == 3 * v->colors && set_palette(v)) return 1;
    }
    while (n--) {
        v->row[v->x++] = *buf++;
        if (v->x != v->w) continue;
        GXRect line = {0, v->y, v->w, 1};
        if (v->indexed) {
            GXRect src = {0, 0, v->w, 1};
            if (gfx2_draw_put(v->indexed, src, v->row, v->w) ||
                gfx2_draw_copy(v->screen, line, v->indexed, src, NULL)) return 1;
        } else if (gfx2_draw_put(v->screen, line, v->row, v->w)) return 1;
        v->x = 0;
        v->y++;
        if (v->y % BAND == 0 || v->y == v->h) {
            int top = (v->y - 1) / BAND * BAND;
            GXRect area = {0, top, v->w, v->y - top};
            if (gfx2_draw_present(v->g, &area)) return 1;
        }
    }
    return 0;
}

int main(int argc, char **argv, KernelAPI *api)
{
    if (api->sys_isatty(1)) os32_msg_bind("app:imgview", api->mem_alloc, MSG_IMGVIEW_BUF_BYTES);
    if (argc != 2 || !argv[1][0]) {
        printf("usage: imgview src\n");
        return 3;
    }
    struct View *v = &view;
    if (gfx2_draw_enter(0, &v->g)) goto display_error;
    if (gfx2_draw_screen_info(v->g, &v->w, &v->h, &v->colors) ||
        v->w < 1 || v->h < 1 || v->w > MAX_SIDE || v->h > MAX_SIDE ||
        (v->colors && v->colors != 16 && v->colors != 256) ||
        gfx2_draw_screen(v->g, &v->screen) ||
        (!v->colors && gfx2_draw_create(v->g, v->w, 1, GFX2_FMT_INDEX8, GX_USAGE_CPU, &v->indexed))) {
        gfx2_draw_close(v->g);
        goto display_error;
    }
    if (v->indexed) v->colors = 256;
    char spec[32];
    snprintf(spec, sizeof spec, "idx8 %d %d %u", v->w, v->h, (unsigned)v->colors);
    u32 status = 0;
    int rc = os32_host_conv_image(spec, argv[1], display, v, NULL, &status);
    if (!rc && v->y != v->h) rc = HOST_EIO;
    if (!rc) {
        while (api->kbd_getkey() != 27) {}
    }
    if (gfx2_draw_close(v->g) || rc == HOST_EABORT) goto display_error;
    if (rc == HOST_EINVAL) {
        printf(os32_msg(M_LONG));
        return 3;
    }
    if (rc == HOST_ESERVICE) {
        if (status == 403 || status == 404) printf(os32_msg(M_MISSING));
        else if (status == 422) printf(os32_msg(M_IMAGE));
        else printf(os32_msg(M_STATUS), (unsigned)status);
        return 1;
    }
    if (rc) {
        if (rc == HOST_ELINK) printf(os32_msg(M_LINK));
        else if (rc == HOST_ENODEV) printf(os32_msg(M_NIC));
        else if (rc == HOST_ETIMEOUT) printf(os32_msg(M_TIMEOUT));
        else printf(os32_msg(M_HOST));
        return 2;
    }
    printf(os32_msg(M_CANCELLED));
    return 0;

display_error:
    printf(os32_msg(M_DISPLAY));
    return 1;
}
