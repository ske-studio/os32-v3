#include "os32api.h"
#include "../../lib/bootjson.h"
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
static GFX2_ConnectorInfo current;

struct output {
    GFX2_ConnectorInfo conn;
    GFX2_ModeInfo preferred;
};
static struct output *outputs;
static u32 active_mask;
static int noutputs;

static int read_outputs(int a, const GFX2_AdapterInfo *info)
{
    noutputs = info->connectors;
    outputs = calloc(noutputs, sizeof(*outputs));
    if (!outputs) return OS32_ERR_NOSPC;
    for (int i = 0; i < noutputs; i++) {
        int rc = api->gfx2_connector_info(a, i, &outputs[i].conn);
        if (rc) return rc;
    }
    for (int h = 0; h < info->heads; h++) {
        GFX2_HeadInfo head;
        int rc = api->gfx2_head_info(a, h, &head);
        if (rc) return rc;
        active_mask |= head.connector_mask;
        for (int i = 0; i < noutputs; i++) {
            const GFX2_ConnectorInfo *c = &outputs[i].conn;
            if (!(c->possible_heads & (1u << h)) || !c->preferred_mode_id ||
                c->status != GFX2_CONN_ON || outputs[i].preferred.id) continue;
            for (int f = 0; f <= GFX2_FMT_XRGB8888 && !outputs[i].preferred.id; f++) {
                if (!(head.fmt_scanout & (1u << f))) continue;
                int n = api->gfx2_mode_count(a, h, f);
                if (n < 0) return n;
                for (int j = 0; j < n; j++) {
                    GFX2_ModeInfo m;
                    rc = api->gfx2_mode_get(a, h, f, j, &m);
                    if (rc) return rc;
                    if (m.id == c->preferred_mode_id && (m.conn_mask & (1u << i))) {
                        outputs[i].preferred = m;
                        break;
                    }
                }
            }
        }
    }
    return 0;
}

static void monitor(int i)
{
    static const char *const names[] = {"?", "VGA", "DVI-I", "DVI-D", "TV", "TV", "PC-98"};
    const GFX2_ConnectorInfo *c = &outputs[i].conn;
    const GFX2_ModeInfo *m = &outputs[i].preferred;
    int active = active_mask & (1u << i);
    if (!active && c->status != GFX2_CONN_ON) return;
    if (c->range_src == GFX2_RANGE_DEVICE) {
        printf("this device has fixed modes\n");
        return;
    }
    printf("%c %-6s ", active ? '*' : ' ', c->type < sizeof(names) / sizeof(names[0]) ? names[c->type] : "?");
    if (c->monitor_name[0]) printf("%s  ", c->monitor_name);
    if (m->id) {
        printf("%ux%u  ", m->w, m->h);
        if (m->refresh_mhz) printf("%luHz  ", (m->refresh_mhz + 500) / 1000);
    }
    if (c->range_src == GFX2_RANGE_NONE && (!active || c->type == GFX2_CONN_TV_COMPOSITE ||
                                             c->type == GFX2_CONN_TV_SVIDEO))
        printf("no EDID\n");
    else if (c->range_src == GFX2_RANGE_NONE)
        printf("range unknown: 640x480@60 only\n");
    else if (!c->h_min_khz)
        printf("EDID (no range given)\n");
    else {
        printf("%u-%ukHz  %u-%uHz  ", c->h_min_khz, c->h_max_khz, c->v_min_hz, c->v_max_hz);
        u32 clock = c->pixclk_max_khz;
        if (!clock) printf("-");
        else if (clock % 1000) printf("%lu.%03luMHz", clock / 1000, clock % 1000);
        else printf("%luMHz", clock / 1000);
        printf("  (%s)\n", c->range_src == GFX2_RANGE_EDID ? "EDID" : "declared");
    }
}

static int collect(int test, int show_monitor)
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
    if (show_monitor) return read_outputs(a, &info);
    rc = api->gfx2_head_info(a, 0, &head);
    if (rc) return rc;
    if (!test) {
        for (int i = 0; i < info.connectors; i++) {
            if (!(head.connector_mask & (1u << i))) continue;
            rc = api->gfx2_connector_info(a, i, &current);
            if (rc) return rc;
            break;
        }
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
        for (int i = 0; i < sizes[f]; i++) {
            rc = api->gfx2_mode_get(a, 0, f, i, m);
            if (rc) return rc;
            if (m->conn_mask && !(m->conn_mask & head.connector_mask)) continue;
            if (m->id == head.mode_id) home = m;
            m++;
        }
    }
    count = m - rows;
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

static void list(int bpp, const GFX2_ModeInfo *saved)
{
    for (GFX2_ModeInfo *m = rows; m < rows + count; m++) {
        if (bpp && bits[m->fmt] != bpp) continue;
        char hz[24], khz[24], plus = ' ';
        if (current.preferred_mode_id == m->id) plus = '+';
        frequency(hz, (m->refresh_mhz + 50) / 100, "Hz");
        frequency(khz, m->hsync_khz10, "kHz");
        printf("%c%c%c %lu  %ux%u  %dbit  %s  %s%s%s\n", m == home ? '*' : ' ', plus,
               saved && saved->id == m->id ? '=' : ' ', m->id, m->w, m->h, bits[m->fmt], hz, khz,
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

static int pick(GX *g, const char *key, GFX2_ModeInfo *mode)
{
    unsigned w, h, bpp, hz;
    if (!bootjson_mode(key,strlen(key),&w,&h,&bpp,&hz)) return OS32_ERR_NOSYS;
    GFX2_ModeWant want = {w,h,bpp,hz};
    return gfx2_draw_mode_pick(g,&want,mode);
}

static int requested(GX *g, int argc, char **argv, GFX2_ModeInfo *mode)
{
    char key[32];
    if (argc == 3 && !home) return OS32_ERR_NOSYS;
    int len;
    if (argc == 3 && diag_decimal(argv[2],32) >= 0) {
        unsigned hz = (home->refresh_mhz + 500) / 1000;
        len = snprintf(key,sizeof(key),"%ux%u-%sbpp",home->w,home->h,argv[2]);
        if (hz && len > 0 && len < (int)sizeof(key))
            len += snprintf(key+len,sizeof(key)-len,"@%u",hz);
    } else if (argc == 3) {
        len = snprintf(key,sizeof(key),"%s-%dbpp",argv[2],bits[home->fmt]);
    } else {
        len = snprintf(key,sizeof(key),"%s-%sbpp%s%s",argv[2],argv[3],
                       argc == 5 ? "@" : "",argc == 5 ? argv[4] : "");
    }
    return len > 0 && len < (int)sizeof(key) ? pick(g,key,mode) : OS32_ERR_NOSYS;
}

static int save(const GFX2_ModeInfo *m)
{
    char key[32] = "";
    if (m) {
        int n = snprintf(key,sizeof(key),"%ux%u-%dbpp",m->w,m->h,bits[m->fmt]);
        if (m->refresh_mhz)
            snprintf(key+n,sizeof(key)-n,"@%lu",(m->refresh_mhz+500)/1000);
    }
    int rc = api->bootcfg_update("GFXMODE",key,0);
    if (rc) printf("gfxmode: could not save (%d)\n",rc);
    else if (m) printf("gfxmode: saved %s (the GUI uses it from its next start)\n",key);
    else printf("gfxmode: saved default\n");
    return !!rc;
}

static int save_monitor(int clear, char **argv)
{
    int rc = api->bootcfg_update("MON_CLK","",0);
    if (rc) {
        printf("gfxmode: could not clear monitor clock (%d)\n",rc);
        return 1;
    }
    if (api->bootcfg_update("MON_H",clear ? "" : argv[2],0) ||
        api->bootcfg_update("MON_V",clear ? "" : argv[3],0) ||
        (!clear && api->bootcfg_update("MON_CLK",argv[4],0))) {
        printf("gfxmode: monitor range not saved; no range is declared\n");
        return 1;
    }
    printf("gfxmode: monitor range %s (from next boot)\n",clear ? "cleared" : "saved");
    for (int i = 0; i < noutputs; i++)
        if (outputs[i].conn.range_src == GFX2_RANGE_DEVICE) {
            printf("this device has fixed modes\n");
            break;
        }
    return 0;
}

static int valid_monitor(char **argv)
{
    unsigned lo, hi;
    return bootjson_range(MON_HORIZONTAL,argv[2],strlen(argv[2]),&lo,&hi) &&
           bootjson_range(MON_VERTICAL,argv[3],strlen(argv[3]),&lo,&hi) &&
           bootjson_range(MON_CLOCK,argv[4],strlen(argv[4]),&lo,&hi);
}

int main(int argc, char **argv, KernelAPI *kernel)
{
    api = kernel;
    int show_monitor = argc >= 2 && !strcmp(argv[1], "monitor");
    int clear = show_monitor && argc == 3 && !strcmp(argv[2],"none");
    int test = argc > 1 && !strcmp(argv[1], "test");
    int set = argc > 1 && !strcmp(argv[1], "set");
    int bpp = argc == 3 ? diag_decimal(argv[2],32) : 0;
    if (set && argc == 3 && !strcmp(argv[2],"default")) return save(NULL);
    if (argc < 2 || (show_monitor ? argc != 2 && !clear && !(argc == 5 && valid_monitor(argv)) :
        set || (test && (argc > 3 || bpp < 0)) ? argc < 3 || argc > 5 :
        (argc > 3 || (!test && strcmp(argv[1], "list")) ||
         ((test || argc == 3) && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 32)))) {
        printf("Usage: gfxmode list [bpp] | monitor [<h-h> <v-v> <MHz>|none] | test <bpp>|<WxH> [bpp] [Hz] | set <bpp>|<WxH> [bpp] [Hz]|default\n");
        return 2;
    }
    GX *g = NULL;
    GFX2_ModeInfo choice, *m = NULL;
    int key = -1, close_rc = 0, outcome = 0;
    int rc = gfx2_draw_enter(0, &g);
    if (!rc) {
        stage = "enumerate modes";
        rc = collect(test || set, show_monitor);
        if (!rc && set) {
            rc = requested(g,argc,argv,&choice);
        } else if (!rc && !test && !show_monitor) {
            char saved[32];
            if (api->bootcfg_get("GFXMODE",saved,sizeof(saved)) == 1 && !pick(g,saved,&choice))
                m = &choice;
        } else if (!rc && test) {
            if (argc == 3 && bpp > 0) m = choose(bpp);
            else if (!requested(g,argc,argv,&choice)) {
                m = &choice;
                bpp = bits[m->fmt];
            }
            if (!m) {
                stage = "not in the mode list of this device and monitor";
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
    if (set && rc == OS32_ERR_NOSYS && !close_rc)
        printf("gfxmode: not in the mode list of this device and monitor\n");
    else if (rc) printf("gfxmode: %s (%d), back to console (close %d)\n", stage, rc, close_rc);
    else if (show_monitor) {
        if (argc > 2) rc = save_monitor(clear,argv);
        else for (int i = 0; i < noutputs; i++) monitor(i);
    }
    else if (set) rc = save(&choice);
    else if (!test) list(bpp,m);
    else {
        char hz[24];
        frequency(hz, (m->refresh_mhz + 50) / 100, "Hz");
        int ch = key & 255;
        outcome = key < 0 ? 12 : (ch == '\r' || ch == '\n') ? 10 : 11;
        const char *result = outcome == 12 ? "timeout" : outcome == 10 ? "seen" : "cancelled";
        printf("gfxmode: %ux%u %dbit %s %s, back to console (close %d)\n",
               m->w, m->h, bpp, hz, result, close_rc);
    }
    free(outputs);
    free(rows);
    return rc ? 1 : outcome;
}
