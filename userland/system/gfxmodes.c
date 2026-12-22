#include "os32api.h"
#include "os32_gfx2_draw.h"
#include "../lib/rt/diag_wait.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static KernelAPI *api;
static const int bits[] = {4, 8, 16, 32};
static const char *stage = "enter";
static GFX2_ModeInfo *rows, *home;
static int count;
static u32 preferred[32];
static int connectors;

static int collect(int test)
{
    GFX2_AdapterInfo info;
    GFX2_HeadInfo head;
    int n = api->gfx2_adapter_count(), a, rc;
    if (n < 0) return n;
    for (a = 0; a < n; a++) {
        rc = api->gfx2_adapter_info(a, &info);
        if (rc) return rc;
        if (info.flags & GFX2_AF_ACTIVE) break;
    }
    if (a == n) return OS32_ERR_NOSYS;
    rc = api->gfx2_head_info(a, 0, &head);
    if (rc) return rc;
    connectors = test ? 0 : info.connectors;
    for (int i = 0; i < connectors; i++) {
        GFX2_ConnectorInfo c;
        rc = api->gfx2_connector_info(a, i, &c);
        if (rc) return rc;
        preferred[i] = c.preferred_mode_id;
    }
    int sizes[4] = {0};
    for (int f = 0; f <= GFX2_FMT_XRGB8888; f++) {
        if (!(head.fmt_scanout & (1u << f))) continue;
        sizes[f] = api->gfx2_mode_count(a, 0, f);
        if (sizes[f] < 0) return sizes[f];
        count += sizes[f];
    }
    if (!count) return OS32_ERR_NOSYS;
    rows = malloc(count * sizeof(*rows));
    if (!rows) return OS32_ERR_NOSPC;
    GFX2_ModeInfo *m = rows;
    for (int f = 0; f <= GFX2_FMT_XRGB8888; f++) {
        for (int i = 0; i < sizes[f]; i++, m++) {
            rc = api->gfx2_mode_get(a, 0, f, i, m);
            if (rc) return rc;
            if (m->id == head.mode_id) home = m;
        }
    }
    return 0;
}

static GFX2_ModeInfo *choose(int bpp)
{
    if (!home) return NULL;
    if (bits[home->fmt] == bpp) return home;
    GFX2_ModeInfo *best = NULL;
    for (GFX2_ModeInfo *m = rows; m < rows + count; m++) {
        if (bits[m->fmt] == bpp && m->id > home->id && (!best || m->id < best->id) &&
            m->w == home->w && m->h == home->h && m->pixclk_khz == home->pixclk_khz &&
            m->htotal == home->htotal && m->vtotal == home->vtotal && m->flags == home->flags)
            best = m;
    }
    return best;
}

static void frequency(char *buf, u32 tenths, const char *unit)
{
    if (tenths) snprintf(buf, 24, "%lu.%lu%s", tenths / 10, tenths % 10, unit);
    else strcpy(buf, "-");
}

static void list(int bpp)
{
    for (GFX2_ModeInfo *m = rows; m < rows + count; m++) {
        if (bpp && bits[m->fmt] != bpp) continue;
        char hz[24], khz[24], plus = ' ';
        for (int i = 0; i < connectors; i++)
            if (preferred[i] == m->id) plus = '+';
        frequency(hz, m->refresh_mhz / 100, "Hz");
        frequency(khz, m->hsync_khz10, "kHz");
        printf("%c%c %lu  %ux%u  %dbit  %s  %s%s%s\n", m == home ? '*' : ' ', plus,
               m->id, m->w, m->h, bits[m->fmt], hz, khz,
               m->flags & GFX2_MODE_INTERLACE ? " i" : "",
               m->flags & GFX2_MODE_DBLSCAN ? " d" : "");
    }
}

static int box(GXSurface *s, int x, int y, int w, int h, u32 rgb)
{
    return gfx2_draw_fill(s, (GXRect){x,y,w,h}, (GXColor){GX_COLOR_ARGB, 0xff000000 | rgb});
}

static int pattern(GX *g, const GFX2_ModeInfo *m)
{
    static const u32 colors[] = {0xff0000,0x00ff00,0x0000ff,0xffff00,0x00ffff,0xff00ff,0xffffff,0};
    GXSurface *s;
    int w = m->w, h = m->h, rc = gfx2_draw_screen(g, &s);
    for (int i = 0; !rc && i < 8; i++)
        rc = box(s, i*w/8, 0, (i+1)*w/8-i*w/8, h/2, colors[i]);
    for (int i = 0; !rc && i < 256; i++)
        rc = box(s, i*w/256, h/2, (i+1)*w/256-i*w/256, h-h/2, i*0x010101);
    for (int i = 0; !rc && i < 4; i++) {
        int x = (i & 1) ? w-24 : 0, y = (i & 2) ? h-24 : 0;
        rc = box(s, x, y, 24, 24, 0xffffff);
        if (!rc) rc = box(s, x+2, y+2, 20, 20, 0);
    }
    /* 3x5 digits and x, one octal digit per row. */
    static const unsigned glyph[] = {075557,026227,071747,071717,055711,074717,
                                     074757,071111,075757,075717,005250};
    char label[24];
    int len = snprintf(label, sizeof(label), "%ux%u %d", m->w, m->h, bits[m->fmt]);
    int left = (w - len*16)/2;
    if (!rc) rc = box(s, left-4, h/2-14, len*16+8, 28, 0);
    for (int i = 0; !rc && i < len; i++) {
        if (label[i] == ' ') continue;
        unsigned mask = glyph[label[i] == 'x' ? 10 : label[i]-'0'];
        for (int j = 0; !rc && j < 15; j++)
            if (mask & (1u << (14-j)))
                rc = box(s, left+i*16+j%3*4, h/2-10+j/3*4, 4, 4, 0xffffff);
    }
    return rc;
}

int main(int argc, char **argv, KernelAPI *kernel)
{
    api = kernel;
    int test = argc > 1 && !strcmp(argv[1], "test"), bpp = 0;
    if (argc == 3) {
        if (!strcmp(argv[2], "4")) bpp = 4;
        if (!strcmp(argv[2], "8")) bpp = 8;
        if (!strcmp(argv[2], "16")) bpp = 16;
        if (!strcmp(argv[2], "32")) bpp = 32;
    }
    if (argc < 2 || argc > 3 || (!test && strcmp(argv[1], "list")) ||
        ((test || argc == 3) && !bpp)) {
        printf("Usage: gfxmode list [bpp] | gfxmode test <bpp> (4, 8, 16, 32)\n");
        return 2;
    }
    GX *g = NULL;
    GFX2_ModeInfo *m = NULL;
    int key = -1, close_rc = 0;
    int rc = gfx2_draw_enter(0, &g);
    if (!rc) {
        stage = "enumerate modes";
        rc = collect(test);
        if (!rc && test) {
            m = choose(bpp);
            if (!m) {
                stage = "no matching mode";
                rc = OS32_ERR_NOSYS;
            } else {
                stage = "set mode";
                rc = gfx2_draw_mode(g, m->id);
                if (!rc) { stage = "draw"; rc = pattern(g, m); }
                if (!rc) { stage = "present"; rc = gfx2_draw_present(g, NULL); }
                if (!rc) key = diag_wait_key(api, 10);
            }
        }
        close_rc = gfx2_draw_close(g);
        if (!rc && close_rc) { stage = "close"; rc = close_rc; }
    }
    if (rc) printf("gfxmode: %s (%d), back to console (close %d)\n", stage, rc, close_rc);
    else if (!test) list(bpp);
    else {
        char hz[24];
        frequency(hz, m->refresh_mhz / 100, "Hz");
        int ch = key & 255;
        const char *result = key < 0 ? "timeout" : (ch == '\r' || ch == '\n') ? "seen" : "cancelled";
        printf("gfxmode: %ux%u %dbit %s %s, back to console (close %d)\n",
               m->w, m->h, bpp, hz, result, close_rc);
    }
    free(rows);
    return !!rc;
}
