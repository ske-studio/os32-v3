/* GFX_LIB2_D8 §5. Both machines use INDEX8 transfers and head zero. */
#include "os32api.h"
#include "../lib/rt/diag_wait.h"
#include "../lib/gfx/libos32gfx2.h"
#include "../lib/gfx/v2/mpeg_int.h"
#include "os32_g3d.h"
#include "os32_gfx2_ext2d.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static KernelAPI *api;
static int seconds;
int gfxdiag_legacy(KernelAPI *api, int step, int seconds, const char **where, int *height);

static void print(const char *s)
{
    while (*s) api->shell_putchar(*s++, ATTR_WHITE);
}

#include "gfxdiag_mpeg.h"

enum { MPEG_W = 720, MPEG_H = 480, MPEG_MB = MPEG_W/16 * (MPEG_H/16) };

struct time_input {
    GFX2_MpegHead head;
    GFX2_MpegItem item[MPEG_MB];
    u32 level[MPEG_MB*6*8];
};

static void time_blocks(struct time_input *blocks, GFX2_VideoAllocation *frames, int coded)
{
    blocks->head = (GFX2_MpegHead){.dst = frames[0].frame,
                                  .src = {frames[1].frame, frames[2].frame}};
    memset(blocks->head.matrix, 16, sizeof(blocks->head.matrix));
    memset(blocks->item, 0, sizeof(blocks->item));
    u32 *v = blocks->level;
    for (int j = 0; j < MPEG_MB; ++j) {
        GFX2_MpegItem *c = &blocks->item[j];
        c->mbx = j % (MPEG_W/16);
        c->mby = j / (MPEG_W/16);
        c->pred = GFX2_MPEG_PRED_FRAME;
        /* 色差でも半画素になるよう、内向きに 3 と 7 を使う。 */
        int sx = c->mbx < MPEG_W/32 ? 1 : -1, sy = c->mby < MPEG_H/32 ? 1 : -1;
        c->tap[0][0] = (GFX2_MpegTap){1, 0, 3*sx, 7*sy};
        c->tap[0][1] = (GFX2_MpegTap){2, 0, 7*sx, 3*sy};
        if (!coded) continue;
        c->cbp = 63;
        c->scale = 2;
        for (int b = 0; b < 6; ++b) {
            c->n[b] = 8;
            *v++ = GFX2_MPEG_WORD(0, 4);
            *v++ = GFX2_MPEG_WORD(1, -2);
            *v++ = GFX2_MPEG_WORD(8, 1);
            *v++ = GFX2_MPEG_WORD(16, -2);
            *v++ = GFX2_MPEG_WORD(9, -2);
            *v++ = GFX2_MPEG_WORD(2, 1);
            *v++ = GFX2_MPEG_WORD(17, 1);
            *v++ = GFX2_MPEG_WORD(24, 1);
        }
    }
}

enum { MPEG_RUNS = 20 };

static u32 time_median(u32 *us, int n)
{
    for (int j = 1; j < n; ++j) {
        u32 t = us[j];
        int i = j;
        while (i && us[i-1] > t) {
            us[i] = us[i-1];
            --i;
        }
        us[i] = t;
    }
    return us[n/2]/10;
}

static int time_picture(GX *g, const struct time_input *mb, u32 *mid)
{
    int how = gfx2_mpeg_items(g, &mb->head, mb->item, MPEG_MB, mb->level);
    if (how < 0) return how;
    if (mid) {
        u32 hi;
        int rc = api->sys_time_now(mid, &hi);
        if (rc) return rc;
    }
    for (int p = 0; p < 2; ++p) {
        void *va;
        u32 pitch, sid = mb->head.dst.p[p].sid;
        int rc = api->gfx2_lock(sid, GFX2_LOCK_READONLY, &va, &pitch);
        if (!rc) rc = api->gfx2_unlock(sid);
        if (rc) return rc;
    }
    return how;
}

static int time_route(GX *g, const struct time_input *mb, int route,
                      char *out, int size, char *part, int room)
{
    gfx2_mpeg_route(route);
    int rc = time_picture(g, mb, NULL);
    if (rc < 0) goto fail;
    if (route && rc == GFX2_HOW_SW) {
        if (part) snprintf(part, room, "SKIP\n");
        snprintf(out, size, "SKIP\n");
        return 0;
    }
    u32 us[MPEG_RUNS], call[MPEG_RUNS], wait[MPEG_RUNS], total = 0;
    int n = 0;
    while (n < MPEG_RUNS && total < 10000000) {
        u32 start, mid, end, hi;
        rc = api->sys_time_now(&start, &hi);
        if (rc) goto fail;
        rc = time_picture(g, mb, part ? &mid : NULL);
        if (rc < 0) goto fail;
        rc = api->sys_time_now(&end, &hi);
        if (rc) goto fail;
        if (part) {
            call[n] = mid - start;
            wait[n] = end - mid;
        }
        us[n] = end - start;
        total += us[n++];
    }
    if (part) {
        u32 c = time_median(call, n), w = time_median(wait, n);
        snprintf(part, room, "call=%lu.%02lums wait=%lu.%02lums\n",
                 c/100, c%100, w/100, w%100);
    }
    u32 med = time_median(us, n);
    u32 min = us[0]/10;
    snprintf(out, size, "n=%d min=%lu.%02lums med=%lu.%02lums\n",
             n, min/100, min%100, med/100, med%100);
    return 0;
fail:
    if (part) snprintf(part, room, "FAIL\n");
    snprintf(out, size, "FAIL rc=%d\n", rc);
    return 1;
}

static void time_compute(const struct time_input *blocks, int idct)
{
    const u32 *level = blocks->level;
    volatile u32 sum = 0;
    for (int j = 0; j < MPEG_MB; ++j) {
        const GFX2_MpegItem *c = &blocks->item[j];
        for (unsigned b = 0; b < 6; ++b) {
            if (idct) {
                short out[64] __attribute__((aligned(16)));
                mpeg_residual(&blocks->head, c, b, level, out);
                sum += out[0];
            } else {
                u32 words[65];
                mpeg_iq_words(blocks->head.matrix[1], c->scale, 0, 0, level, c->n[b], words);
                sum += words[0];
            }
            level += c->n[b];
        }
    }
}

static void time_copy(void *va, u32 pitch, const u32 *src)
{
    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < MPEG_H; ++y) {
            volatile u32 *dst = (volatile u32 *)((u8 *)va + y*pitch);
            const u32 *row = src + y*(MPEG_W/4);
            for (int x = 0; x < MPEG_W/4; ++x) dst[x] = row[x];
        }
    }
}

enum { PART_IQ, PART_IDCT, PART_WRITE };

static int time_part(const struct time_input *blocks, const u32 *src, int part, char line[80])
{
    static const char *const names[] = {"iq", "iq+idct", "write"};
    int len = snprintf(line, 80, "mpeg part %s: ", names[part]);
    u32 us[MPEG_RUNS], sid = blocks->head.dst.p[0].sid;
    int rc;
    for (int i = -1; i < MPEG_RUNS; ++i) {
        void *va;
        u32 pitch, start, end, hi;
        if (part == PART_WRITE) {
            rc = api->gfx2_lock(sid, GFX2_LOCK_DISCARD, &va, &pitch);
            if (rc) goto fail;
        }
        rc = api->sys_time_now(&start, &hi);
        if (!rc) {
            if (part == PART_WRITE) time_copy(va, pitch, src);
            else time_compute(blocks, part == PART_IDCT);
            rc = api->sys_time_now(&end, &hi);
        }
        if (part == PART_WRITE) {
            int unlock = api->gfx2_unlock(sid);
            if (!rc) rc = unlock;
        }
        if (rc) goto fail;
        if (i >= 0) us[i] = end - start;
    }
    u32 med = time_median(us, MPEG_RUNS);
    if (part == PART_WRITE)
        len += snprintf(line + len, 80 - len, "%d bytes ", 3*MPEG_W*MPEG_H);
    snprintf(line + len, 80 - len, "med=%lu.%02lums\n", med/100, med%100);
    return 0;
fail:
    snprintf(line + len, 80 - len, "FAIL rc=%d\n", rc);
    return 1;
}

static int mpeg_time(void)
{
    static const char *const names[] = {"hw", "shader", "cpu"};
    static const int routes[] = {1, 2, 0};
    GX *g;
    GFX2_VideoAllocation frames[3];
    GFX2_ExtCaps caps;
    struct time_input *blocks = NULL;
    u32 *src = NULL;
    char lines[13][80], status[64];
    int n = 0, rows = 0, parts = 6, failed = 0;
    u32 ag = 0;
    if (mpeg_enter(&g)) return 1;
    int a, count = api->gfx2_adapter_count();
    int rc = count < 0 ? count : OS32_ERR_NOSYS;
    for (a = 0; a < count; ++a) {
        GFX2_AdapterInfo info;
        rc = api->gfx2_adapter_info(a, &info);
        if (rc) goto done;
        if (info.flags & GFX2_AF_ACTIVE) break;
        rc = OS32_ERR_NOSYS;
    }
    if (rc) goto done;
    rc = api->gfx2_adapter_gen(a, &ag);
    if (!rc) rc = api->gfx2_ext_caps(a, ag, GFX2_EXT_MPEG_BLOCK, &caps);
    if (rc) goto done;
    for (; n < 3; ++n) {
        rc = gfx2_video_create(a, ag, GFX2_VIDEO_FMT_NV12, MPEG_W, MPEG_H,
                               caps.now_hw ? GFX2_POOL_VRAM : GFX2_POOL_SYSMEM, &frames[n]);
        if (rc) goto done;
    }
    for (int f = 1; f < 3; ++f) {
        rc = nv_fill(&frames[f].frame, f);
        if (rc) goto done;
    }
    blocks = malloc(sizeof(*blocks));
    src = malloc(MPEG_W*MPEG_H);
    if (!blocks || !src) {
        rc = OS32_ERR_NOSPC;
        goto done;
    }
    memset(src, 0x55, MPEG_W*MPEG_H);
    for (int coded = 1; coded >= 0; --coded) {
        time_blocks(blocks, frames, coded);
        for (int i = 0; i < 3; ++i) {
            char *line = lines[rows++];
            int len = snprintf(line, 80, "mpeg time %s %s: ", names[i], coded ? "coded" : "pred");
            char *part = NULL;
            int room = 0;
            if (routes[i]) {
                part = lines[parts++];
                int prefix = snprintf(part, 80, "mpeg part %s %s: ", names[i], coded ? "coded" : "pred");
                part += prefix;
                room = 80 - prefix;
            }
            failed |= time_route(g, blocks, routes[i], line + len, 80 - len, part, room);
        }
    }
    time_blocks(blocks, frames, 1);
    rows = parts;
    for (int i = PART_IQ; i <= PART_WRITE; ++i)
        failed |= time_part(blocks, src, i, lines[rows++]);
done:
    gfx2_mpeg_route(3);
    free(src);
    free(blocks);
    while (n) gfx2_video_free(a, ag, &frames[--n]);
    gfx2_draw_close(g);
    for (int i = 0; i < rows; ++i) print(lines[i]);
    if (rc) snprintf(status, sizeof(status), "mpegdiag: time FAIL rc=%d\n", rc);
    else snprintf(status, sizeof(status), "mpegdiag: time %s\n", failed ? "FAIL" : "OK");
    print(status);
    return rc || failed;
}

static int child(char **args)
{
    int a = atoi(args[0]), head = atoi(args[1]);
    int x = atoi(args[2]), y = atoi(args[3]), w = atoi(args[4]), h = atoi(args[5]);
    int raw = api->gfx2_present(a, head, x, y, w, h);
    int draw = api->gfx2_present_draw(a, head, x, y, w, h);
    return (raw && raw != OS32_ERR_BUSY) || draw != OS32_ERR_BUSY;
}

static int display(GX *g, u32 a, GFX2_HeadInfo *head, int owner)
{
    GXSurface *screen;
    GXRect r = {head->w / 2 - 1, head->h / 2 - 1, 2, 2};
    GXRect around = {r.x - 1, r.y - 1, 4, 4};
    int rc = gfx2_draw_screen(g, &screen);
    if (!rc) rc = gfx2_draw_fill(screen, around, (GXColor){GX_COLOR_INDEX, owner ? 0 : 15});
    if (!rc) rc = gfx2_draw_present(g, &around);
    if (rc || !owner) return rc;

    rc = gfx2_draw_fill(screen, r, (GXColor){GX_COLOR_INDEX, 15});
    if (!rc)
        rc = gfx2_draw_fill(screen, (GXRect){r.x - 1, r.y, 1, 1}, (GXColor){GX_COLOR_INDEX, 15});
    if (!rc) rc = gfx2_draw_flush(g);
    if (rc) return rc;

    char command[96];
    snprintf(command, sizeof(command), "/bin/gfxdiag.bin child %u %u %d %d %d %d",
             (unsigned)a, (unsigned)head->head, r.x, r.y, r.w, r.h);
    int kind, code;
    rc = api->exec_run(command);
    if (!rc) rc = api->exec_last_result(&kind, &code);
    if (rc) return rc;
    if (kind != EXEC_KIND_EXITED || code) return 1;
    if (diag_wait_key(api, seconds) < 0) return 1; /* Capture A, including the neighbour. */
    rc = gfx2_draw_present(g, &r); /* The adapter orders queued work before the copy. */
    if (!rc) diag_wait_key(api, seconds); /* Capture B inside R only. */
    return rc;
}

static int surface(GX *g, int rotate)
{
    GXSurface *src, *screen;
    GXRect local = {0, 0, 3, 2};
    u8 pixels[] = {1, 2, 3, 4, 0, 6}, got[6];
    int rc = gfx2_draw_create(g, 3, 2, GFX2_FMT_INDEX8, GX_USAGE_CPU, &src);
    if (rc) return rc;
    rc = gfx2_draw_put(src, local, pixels, 3);
    if (!rc) rc = gfx2_draw_get(src, local, got, 3);
    if (!rc && memcmp(pixels, got, sizeof(got))) rc = 1;
    if (!rc && rotate) {
        /* Same crops as gfx2_sdk_golden. The last one loses its left column. */
        static const struct { int cx, angle, scale; u8 expected[6]; } cases[] = {
            {17, 0, 256, {1, 2, 2, 4, 14, 15}},
            {25, 128, 256, {2, 15, 15, 2, 15, 15}},
            {33, 256, 256, {15, 15, 4, 15, 15, 4}},
            {41, 64, 512, {2, 2, 15, 1, 15, 15}},
            {0, 0, 256, {2, 2, 15, 15}}
        };
        rc = gfx2_draw_screen(g, &screen);
        for (unsigned i = 0; !rc && i < sizeof(cases)/sizeof(cases[0]); i++) {
            int cx = cases[i].cx;
            GXRect area = {cx ? cx - 1 : 0, 80, cx ? 3 : 2, 2};
            GXRect box = {cx ? cx - 2 : 0, 79, cx ? 5 : 3, 4};
            rc = gfx2_draw_fill(screen, box, (GXColor){GX_COLOR_INDEX, 15});
            if (!rc && !i) rc = gfx2_draw_fill(screen, (GXRect){cx, 81, 1, 1}, (GXColor){GX_COLOR_INDEX, 14});
            if (!rc && cases[i].scale == 256)
                rc = gfx2_draw_rotated(screen, cx, 81, src, cases[i].angle);
            else if (!rc)
                rc = gfx2_draw_affine(screen, cx, 81, src, cases[i].angle, cases[i].scale,
                                      (GXColor){GX_COLOR_INDEX, 0});
            if (!rc) rc = gfx2_draw_get(screen, area, got, area.w);
            if (!rc && memcmp(cases[i].expected, got, area.w * area.h)) rc = 1;
            if (!rc) rc = gfx2_draw_present(g, &box);
        }
        if (!rc) diag_wait_key(api, seconds); /* Capture all five crops before close. */
    }
    int release = gfx2_draw_free(src);
    return rc ? rc : release;
}

static int mode(GX *g, u32 a, u32 fmt, u32 home)
{
    int n = api->gfx2_mode_count(a, 0, fmt);
    if (n <= 0) return n ? n : 1;
    u32 target = home;
    int found = 0;
    for (int i = 0; i < n; i++) {
        GFX2_ModeInfo m;
        int rc = api->gfx2_mode_get(a, 0, fmt, i, &m);
        if (rc) return rc;
        if (m.id == home) found = 1;
        else target = m.id;
    }
    if (!found) return 1;
    u32 ids[] = {target, home};
    for (int i = 0; i < 2; i++) {
        GFX2_HeadInfo head;
        int rc = gfx2_draw_mode(g, ids[i]);
        if (!rc) rc = api->gfx2_head_info(a, 0, &head);
        if (rc) return rc;
        if (head.mode_id != ids[i]) return 1;
    }
    return 0;
}

static const char *stage = "enter";
static int video_hw = -1;

static int video_caps(u32 a, u32 ag)
{
    u32 codes[47] = {GFX2_EXT_VIDEO_UPLOAD, GFX2_EXT_VIDEO_BLIT};
    int n = 2, hw = 0, bad = 0;
    for (int f = 1; f <= 5; f++) {
        codes[n++] = GFX2_VIDEO_CAP(GFX2_VIDEO_OP_UPLOAD, f, 0);
        for (int k = 0; k <= 3; k++) {
            u32 op = k ? GFX2_VIDEO_OP_BLIT : GFX2_VIDEO_OP_CONVERT;
            codes[n++] = GFX2_VIDEO_CAP(op, f, k);
            codes[n++] = GFX2_VIDEO_CAP(op, f, k) + GFX2_VIDEO_CAP_CORRECT;
        }
    }
    for (int i = 0; i < n; i++) {
        GFX2_ExtCaps c;
        int rc = api->gfx2_ext_caps(a, ag, codes[i], &c);
        if (rc) return rc;
        if (i >= 2 && c.hw == 1) hw++;
        if (c.now_sw != 1 || c.exact != 1) bad = 1;
    }
    video_hw = hw;
    return bad;
}

static int video_column(GX *g, GXSurface *screen, GFX2_VideoFrame frame, const u32 *ref)
{
    u8 data[256];
    int f = frame.fmt, x = 16 + (f - 1) * 48;
    GFX2_VideoUpload up = {.check = 1, .f = frame};
    u32 base = (u32)data;
    if (f <= 2) {
        int swap = f == GFX2_VIDEO_FMT_UYVY;
        for (int i = 0; i < 256; i += 4) {
            int white = i % 32 >= 16;
            data[i + swap] = data[i + 2 + swap] = white ? 235 : 81;
            data[i + 1 - swap] = white ? 128 : 90;
            data[i + 3 - swap] = white ? 128 : 240;
        }
        up.in[0] = (GFX2_VideoInput){base, 0, 32, 256};
    } else {
        int nv = f == GFX2_VIDEO_FMT_NV12, vu = f == GFX2_VIDEO_FMT_YV12;
        for (int i = 0; i < 128; i++) data[i] = i % 16 < 8 ? 81 : 235;
        for (int i = 0; i < 32; i++) {
            data[128 + (nv ? 2*i : i)] = i % 8 < 4 ? (vu ? 240 : 90) : 128;
            data[128 + (nv ? 2*i+1 : i+32)] = i % 8 < 4 ? (vu ? 90 : 240) : 128;
        }
        up.in[0] = (GFX2_VideoInput){base, 0, 16, 128};
        up.in[1] = (GFX2_VideoInput){base + 128, 0, nv ? 16 : 8, nv ? 64 : 32};
        if (!nv) up.in[2] = (GFX2_VideoInput){base + 160, 0, 8, 32};
    }
    stage = "upload";
    int rc = gfx2_video_upload(g, &up);
    if (rc != 1 && rc != 2) return rc ? rc : 1;
    up.check = 0;
    rc = gfx2_video_upload(g, &up);
    if (rc) return rc;
    for (int k = 0; k <= 3; k++) {
        GXRect r = k ? (GXRect){x, 56 + 24*k, 32, 16} : (GXRect){x, 64, 16, 8};
        GFX2_VideoBlitArgs b = {.check = 1, .f = frame, .src = {0, 0, 16, 8},
            .target = r, .op = k ? GFX2_VIDEO_OP_BLIT : GFX2_VIDEO_OP_CONVERT, .filter = k};
        stage = k ? "blit" : "convert";
        rc = gfx2_video_blit(g, screen, &b);
        if (rc != 1 && rc != 2) return rc ? rc : 1;
        b.check = 0;
        rc = gfx2_video_blit(g, screen, &b);
        if (rc) return rc;
        stage = "pixel";
        for (int i = 0; i < 2; i++) {
            u32 got = 0;
            int dx = k ? (i ? 26 : 6) : (i ? 12 : 3);
            rc = gfx2_draw_get(screen, (GXRect){x + dx, r.y + r.h/2, 1, 1}, &got, 4);
            if (rc || ((got ^ ref[i]) & 0x00ffffffu)) return rc ? rc : 1;
        }
    }
    return 0;
}

static int video_palette(GX *g)
{
    u32 rgb[16];
    /* The default 4-plane palette uses intensity 7 or 15 out of 15. */
    for (int i = 0; i < 16; i++)
        rgb[i] = ((i & 2 ? 0x10000 : 0) | (i & 4 ? 0x100 : 0) | (i & 1)) * (i & 8 ? 255 : 119);
    stage = "palette";
    return gfx2_draw_palette(g, 0, 16, rgb);
}

#include "gfxdiag_overlay.h"
static struct overlay_diag overlay;

static int video(GX *g, u32 a, u32 colors)
{
    GXSurface *screen;
    u32 ag, ref[2] = {0};
    stage = "screen";
    int rc = gfx2_draw_screen(g, &screen);
    if (!rc) rc = api->gfx2_adapter_gen(a, &ag);
    if (rc) return rc;
    if (colors) {
        rc = video_palette(g);
        if (rc) return rc;
    }
    stage = "caps";
    rc = video_caps(a, ag);
    if (rc) return rc;
    stage = "reference";
    for (int i = 0; i < 2; i++) {
        GXRect p = {16 + 8*i, 48, 1, 1};
        rc = gfx2_draw_fill(screen, p, (GXColor){GX_COLOR_ARGB, i ? 0xffffffff : 0xffff0000});
        if (!rc) rc = gfx2_draw_get(screen, p, &ref[i], 4);
        if (rc) return rc;
    }
    GFX2_VideoAllocation frames[5];
    int n = 0;
    while (n < 5 && !rc) {
        stage = "create";
        rc = gfx2_video_create(a, ag, n + 1, 16, 8, GFX2_POOL_SYSMEM, &frames[n]);
        if (!rc) rc = video_column(g, screen, frames[n++].frame, ref);
    }
    if (!rc) {
        stage = "present";
        rc = gfx2_draw_present(g, &(GXRect){16, 48, 144, 96});
        if (!rc) rc = gfx2_draw_present(g, &(GXRect){160, 64, 80, 80});
        if (!rc) diag_wait_key(api, seconds);
    }
    while (n) {
        int release = gfx2_video_free(a, ag, &frames[--n]);
        if (!rc && release) { stage = "free"; rc = release; }
    }
    return rc;
}

enum { DRIVER_LINE_CAPACITY = 96 };
static char driver_line[DRIVER_LINE_CAPACITY];

static int scroll(GX *g, const char *driver, int w, int h)
{
    GXSurface *screen;
    GXColor white = {GX_COLOR_INDEX, 15};
    int rc = gfx2_draw_screen(g, &screen);
    for (int y = 0; !rc && y < h; y += 16) {
        GXRect band = {0, y, w, h - y < 16 ? h - y : 16};
        GXColor color = {GX_COLOR_INDEX, 1 + (y / 16) % 6};
        rc = gfx2_draw_fill(screen, band, color);
        char label[12];
        snprintf(label, sizeof(label), "%d", y);
        for (int i = 0; !rc && label[i]; ++i)
            rc = gfx2_draw_putchar(screen, 8 + i * 8, y + 4, label[i], white);
    }
    if (!rc) rc = gfx2_draw_present(g, NULL);
    if (rc) return rc;

    u32 start = api->get_tick(), ticks = (u32)seconds * OS32_TICK_HZ;
    for (int top = 0; top < h; ++top) {
        int how = gfx2_draw_scroll(g, top);
        if (how < 0) return how;
        if (!top)
            snprintf(driver_line, sizeof(driver_line), "gfxdiag scroll driver=%s route=%s rows=%d\n",
                     driver, how == GFX2_HOW_HW ? "device" : "copy", h);
        if (top == h / 2) {
            GXRect line = {0, top - 1, w, 1};
            rc = gfx2_draw_fill(screen, line, white);
            if (!rc) rc = gfx2_draw_present(g, &line);
            if (!rc) rc = gfx2_draw_present(g, NULL);
            if (rc) return rc;
        }
        u32 until = (ticks / h) * (top + 1) + (ticks % h) * (top + 1) / h;
        do api->sys_yield(); while (api->get_tick() - start < until);
    }
    rc = gfx2_draw_scroll(g, GFX2_DRAW_SCROLL_OFF);
    if (!rc) {
        start = api->get_tick();
        while (api->get_tick() - start < OS32_TICK_HZ) api->sys_yield();
    }
    return rc;
}

static char detail[96];

static char volume_line[2][96];

static u32 volume_color(int l, int x, int y, int z)
{
    u32 r = l ? 255 - 85*x : 36*x, g = l ? 255 - 170*y : 85*y, b = l ? 255 - 170*z : 85*z;
    return r << 16 | g << 8 | b;
}

static u16 half(u32 v)                     /* v / 255 の半精度 */
{
    float f = v / 255.0f;
    u32 bits;
    memcpy(&bits, &f, sizeof(bits));
    return v ? (bits >> 13) - (112u << 10) : 0;
}

static int volume_program(G3D *d, u32 stage, const char *text)
{
    u32 code[16], n = 0, id;
    GFX2_3dProgram p;
    int rc = g3d_asm(stage, text, &p, code, 16, NULL, &n);
    if (!rc) rc = g3d_program(d, &p, code, NULL, 0, &id);
    if (rc) return rc;
    p.h.bytes = offsetof(GFX2_3dProgram, code);
    p.sid = id;
    return g3d_state(d, &p.h);
}

static int volume_format(G3D *d, int f)
{
    static const char names[][9] = {"argb8888", "rgba16f"};
    GFX2_SurfaceSpec spec = {.w=8,.h=4,.d=4,.fmt=f ? GFX2_FMT_RGBA16F : GFX2_FMT_ARGB8888,
                             .usage=GFX2_USE_TEXTURE,.shape=GFX2_SHAPE_VOLUME,.levels=2,.samples=1};
    u32 id;
    int rc = g3d_texture(d, &spec, &id);
    if (rc == OS32_ERR_NOSYS) {
        snprintf(volume_line[f], sizeof(volume_line[f]), "gfxdiag 3d volume %s NOSYS\n", names[f]);
        return 0;
    }
    if (rc) return rc;
    for (int l = 0; !rc && l < 2; ++l)
        for (int z = 0; !rc && z < 4 >> l; ++z) {
            u32 px[4*8*2];
            u16 *h = (u16 *)px;
            int w = 8 >> l;
            for (int y = 0; y < 4 >> l; ++y)
                for (int x = 0; x < w; ++x) {
                    u32 c = volume_color(l, x, y, z), i = y*w + x;
                    if (!f) { px[i] = 0xff000000 | c; continue; }
                    h[4*i] = half(c >> 16);
                    h[4*i+1] = half((c >> 8) & 255);
                    h[4*i+2] = half(c & 255);
                    h[4*i+3] = half(255);
                }
            rc = g3d_upload(d, id, l, 0, z, px, w * (f ? 8 : 4));
        }
    GFX2_3dTexture tx = {.h={GFX2_EXT_3D_TEXTURE,sizeof(tx)}, .sid=id, .mip=1,
                         .wrap_s=2, .wrap_t=2, .wrap_r=2};
    if (!rc) rc = g3d_state(d, &tx.h);
    if (!rc) rc = g3d_clear(d, 0x70, 0x00204060, 1.0f, 0);
    for (int l = 0; !rc && l < 2; ++l)
        for (int z = 0; !rc && z < 4 >> l; ++z) {
            G3D_TLV v[4] = {0};
            for (int i = 0; i < 4; ++i) {
                v[i].s = i & 1;
                v[i].t = i >> 1;
                v[i].x = 4 + 12*z + (i & 1) * (8 >> l);
                v[i].y = 4 + 8*l + (i >> 1) * (4 >> l);
                v[i].z = (z + 0.5f) / (4 >> l);
                v[i].rhw = 1;
            }
            rc = g3d_draw_tlv(d, GFX2_PRIM_TRISTRIP, v, 4, NULL, 0);
        }
    for (int l = 0; !rc && l < 2; ++l)
        for (int z = 0; !rc && z < 4 >> l; ++z) {
            u32 got[32];
            int w = 8 >> l, h = 4 >> l;
            rc = g3d_read(d, 4 + 12*z, 4 + 8*l, w, h, got);
            for (int i = 0; !rc && i < w*h; ++i) {
                u32 want = volume_color(l, i % w, i / w, z);
                for (int k = 0; !rc && k < 24; k += 8) {
                    int diff = (int)((got[i] >> k) & 255) - (int)((want >> k) & 255);
                    if (diff >= -8 && diff <= 8) continue;
                    snprintf(volume_line[f], sizeof(volume_line[f]),
                             "gfxdiag 3d volume %s FAIL L%d(%d,%d,%d) want=%06lx got=%06lx\n",
                             names[f], l, i % w, i / w, z, want, got[i] & 0xffffff);
                    rc = 1;
                }
            }
        }
    if (!rc) snprintf(volume_line[f], sizeof(volume_line[f]), "gfxdiag 3d volume %s OK\n", names[f]);
    int end = g3d_free(d, id);
    return rc ? rc : end;
}

static int volume_3d(GX *g, const GFX2_Caps *caps)
{
    if (caps->ps_version != 1 || caps->vs_version != 1 || caps->max_tex_d < 4) {
        strcpy(volume_line[0], "gfxdiag 3d volume argb8888 NOSYS\n");
        strcpy(volume_line[1], "gfxdiag 3d volume rgba16f NOSYS\n");
        return 0;
    }
    G3D *d;
    int rc = g3d_open(g, 64, 64, G3D_ROUTE_PROGRAM, &d);
    if (rc) return rc;
    rc = volume_program(d, 1, "MOV o.pos, in.pos\nMOV o.tex0.xy, in.tex0\nMOV o.tex0.z, in.pos.z\n");
    if (!rc) rc = volume_program(d, 0, "TEX r1, in.tex0, tex3D 0\nMOV o.color, r1\n");
    if (!rc) {
        rc = volume_format(d, 0);
        int second = volume_format(d, 1);
        if (!rc) rc = second;
    }
    int end = g3d_close(d);
    return rc ? rc : end;
}

static int check_3d(GX *g, const char *driver)
{
    G3D *d;
    int rc = g3d_open(g, 64, 64, G3D_ROUTE_AUTO, &d);
    if (rc == OS32_ERR_NOSYS) snprintf(detail, sizeof(detail), "gfxdiag 3d NOSYS\n");
    if (rc) return rc;
    u32 route;
    GFX2_Caps caps;
    rc = g3d_info(d, &route, &caps);
    if (!rc)
        snprintf(driver_line, sizeof(driver_line), "gfxdiag 3d driver=%s route=%s tex=%lux%lu\n",
                 driver, route == G3D_ROUTE_CPU ? "cpu" : route == G3D_ROUTE_FIXED ? "fixed" : "program",
                 (u32)caps.max_tex_stages, (u32)caps.max_tex_w);
    GFX2_3dDepthStencil ds = {.h={GFX2_EXT_3D_DEPTH_STENCIL,sizeof(ds)},
                              .flags=3, .zfunc=GFX2_CMP_LESS};
    if (!rc) rc = g3d_state(d, &ds.h);
    if (!rc) rc = g3d_clear(d, GFX2_CLEAR_DEPTH | 0x70, 0x00204060, 1.0f, 0);
    for (int pass = 0; !rc && pass < 2; ++pass) {
        G3D_TLV v[3] = {{.x=8,.y=8}, {.x=56,.y=8}, {.x=8,.y=56}};
        for (int i = 0; i < 3; ++i) {
            v[i].rhw = 1;
            v[i].spec = 0xff000000;
            v[i].z = pass ? 0.75f : 0.5f;
            v[i].color = pass ? 0xff00ff00 : 0xffff0000;
        }
        rc = g3d_draw_tlv(d, GFX2_PRIM_TRIANGLES, v, 3, NULL, 0);
    }
    for (int i = 0; !rc && i < 2; ++i) {
        int xy = i ? 60 : 16;
        u32 got, want = i ? 0x204060 : 0xff0000;
        rc = g3d_read(d, xy, xy, 1, 1, &got);
        for (int k = 0; !rc && k < 24; k += 8) {
            int diff = (int)((got >> k) & 255) - (int)((want >> k) & 255);
            if (diff < -8 || diff > 8) {
                snprintf(detail, sizeof(detail), "gfxdiag 3d FAIL (%d,%d) want=%08lx got=%06lx\n",
                         xy, xy, want, got & 0xffffff);
                rc = 1;
            }
        }
    }
    int end = g3d_close(d);
    if (!rc) rc = end;
    return rc ? rc : volume_3d(g, &caps);
}

static char properties[192];

static int device(u32 a)
{
    static const u32 items[] = {1,2,3,4,5,8};
    static const char suffix[][3] = {"C","%","","","uV",""};
    char value[6][20];
    u32 gen;
    int rc = api->gfx2_adapter_gen(a, &gen);
    if (rc) return rc;
    for (int i = 0; i < 6; ++i) {
        u32 v = 0;
        GFX2_Prop p = {.h={GFX2_EXT_PROP,sizeof(p)}, .item=items[i], .out=(u32)&v};
        rc = api->gfx2_extended(a, gen, &p.h);
        if (rc == OS32_ERR_NOSYS) strcpy(value[i], "-");
        else if (rc) return rc;
        else if (!i) {
            u32 tenths = ((long)v < 0 ? 0-v : v)/100;
            snprintf(value[i], sizeof(value[i]), "%s%lu.%luC",
                     (long)v < 0 && tenths ? "-" : "", tenths/10, tenths%10);
        } else snprintf(value[i], sizeof(value[i]), "%lu%s", v, suffix[i]);
    }
    snprintf(properties, sizeof(properties),
             "gfxdiag dev temp=%s\ngfxdiag dev fan=%s\ngfxdiag dev clock=%s/%skHz\n"
             "gfxdiag dev volt=%s\ngfxdiag dev level=%s\n",
             value[0], value[1], value[2], value[3], value[4], value[5]);
    return 0;
}

enum { STRETCH_MAX_SCALE = 10 };
static char stretch_lines[STRETCH_MAX_SCALE - 1][96];

static int stretch_submit(u32 a, u32 gen, const GFX2_Op *op)
{
    u32 done = 0, fence = 0;
    int rc = api->gfx2_submit(a, op, 1, gen, &done, &fence);
    if (fence) {
        int wait = api->gfx2_fence_wait(a, fence, 1000);
        if (!rc) rc = wait;
    }
    return rc ? rc : done != 1;
}

static u8 stretch_pixel(int x, int y)
{
    return (u8)(x + 37 * y);
}

static int stretch8(u32 a, u32 gen)
{
    enum { W = 520, H = 456, ROWS = 8, GUARD = 0xa5 };
    u8 *buf = malloc(W * ROWS);
    if (!buf) return OS32_ERR_NOSPC;
    u32 src = 0, dst = 0;
    int rc;
    for (int pool = GFX2_POOL_VRAM; ; pool = GFX2_POOL_SYSMEM) {
        rc = api->gfx2_surface_create(a, 256, 224, GFX2_FMT_INDEX8, pool,
                                      GFX2_USE_RENDER2D, &src);
        if (!rc) rc = api->gfx2_surface_create(a, W, H, GFX2_FMT_INDEX8, pool,
                                               GFX2_USE_RENDER2D, &dst);
        if (rc != OS32_ERR_NOSPC || pool == GFX2_POOL_SYSMEM) break;
        if (src) {
            rc = api->gfx2_surface_free(src);
            if (rc) break;
            src = 0;
        }
    }
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA,.dst=src,.data=(u32)buf,.pitch=256,.dw=256,.dh=ROWS};
    for (int y = 0; !rc && y < 224; y += ROWS) {
        for (int i = 0; i < 256 * ROWS; ++i)
            buf[i] = stretch_pixel(i % 256, y + i / 256);
        put.dy = y;
        rc = stretch_submit(a, gen, &put);
    }
    put.dst = dst;
    put.pitch = put.dw = W;
    int software = 0;
    for (int scale = 2; !rc && scale <= STRETCH_MAX_SCALE; ++scale) {
        int k = scale - 2;
        int sw = (W - 8) / scale, sh = (H - 8) / scale;
        GFX2_Op op = {.op=GFX2_OP_STRETCH,.rop=GFX2_ROP_SRCCOPY,.src=src,.dst=dst,
            .sw=sw,.sh=sh,.dx=4,.dy=4,.dw=sw*scale,.dh=sh*scale,.flags=GFX2_F_CLIP,
            .cx=4,.cy=4,.cw=sw*scale,.ch=sh*scale};
        if (scale > 2) {
            op.cx += 1;
            op.cy += 3;
            op.cw = op.dw - 2;
            op.ch = op.dh - 4;
        }
        u32 how, start, end, hi;
        rc = api->gfx2_check_actual(a, gen, &op, &how);
        if (rc) break;
        software |= how != GFX2_HOW_HW;
        memset(buf, GUARD, W * ROWS);
        for (int y = 0; !rc && y < H; y += ROWS) {
            put.dy = y;
            rc = stretch_submit(a, gen, &put);
        }
        if (!rc) rc = api->sys_time_now(&start, &hi);
        if (!rc) rc = stretch_submit(a, gen, &op);
        if (!rc) rc = api->sys_time_now(&end, &hi);
        if (rc) break;
        GFX2_Op get = {.op=GFX2_OP_READBACK,.src=dst,.data=(u32)buf,.pitch=W,.sw=W,.sh=ROWS};
        int pixels = 0, guards = 0;
        for (int y = 0; !rc && y < H; y += ROWS) {
            get.sy = y;
            rc = stretch_submit(a, gen, &get);
            if (rc) break;
            for (int i = 0; i < W * ROWS; ++i) {
                int x = i % W, row = y + i / W;
                if (x >= op.cx && x < op.cx + op.cw && row >= op.cy && row < op.cy + op.ch)
                    pixels += buf[i] != stretch_pixel((x - op.dx) / scale, (row - op.dy) / scale);
                else guards += buf[i] != GUARD;
            }
        }
        if (rc) break;
        snprintf(stretch_lines[k], sizeof(stretch_lines[k]),
                 "gfxdiag stretch8 %s scale=%d %s %luus pixel_errors=%d guard_errors=%d\n",
                 scale == 2 ? "full" : "clip", scale,
                 how == GFX2_HOW_HW ? "HW" : "SW", end - start, pixels, guards);
        rc = pixels || guards;
    }
    if (dst && api->gfx2_surface_free(dst) && !rc) rc = 1;
    if (src && api->gfx2_surface_free(src) && !rc) rc = 1;
    free(buf);
    if (!rc && software) snprintf(detail, sizeof(detail), "gfxdiag stretch8 FAIL not HW\n");
    return rc;
}

struct pal_result {
    u32 us;
    int pixels, guards;
    int done;
};

static struct pal_result pal_results[2][12];

static void print_pal(const char *fmt, const struct pal_result *r)
{
    if (!r[0].done) return;
    char line[80];
    snprintf(line, sizeof(line), "%s full %luus %d/%d", fmt, r[0].us, r[0].pixels, r[0].guards);
    print(line);
    if (r[11].done) {
        snprintf(line, sizeof(line), "  table %luus %d/%d", r[11].us, r[11].pixels, r[11].guards);
        print(line);
    }
    print("\n");
    for (int i = 1; i <= 10 && r[i].done; i += 5) {
        snprintf(line, sizeof(line), "  scale %d-%d us:", i, i + 4);
        print(line);
        for (int k = i; k < i + 5 && r[k].done; ++k) {
            snprintf(line, sizeof(line), " %lu", r[k].us);
            print(line);
        }
        print("\n  px/g:");
        for (int k = i; k < i + 5 && r[k].done; ++k) {
            snprintf(line, sizeof(line), " %d/%d", r[k].pixels, r[k].guards);
            print(line);
        }
        print("\n");
    }
}

static u32 pal_color(u32 i, int second)
{
    u32 rgb = i << 16 | (255 - i) << 8 | ((i * 73) & 255);
    return second ? rgb ^ 0xffffff : rgb;
}

static int pal_format(u32 a, u32 gen, int fmt, struct pal_result *results)
{
    enum { W = 520, H = 456, ROWS = 8 };
    int cpp = fmt == GFX2_FMT_RGB565 ? 2 : 4;
    u8 *buf = malloc(W * ROWS * cpp);
    if (!buf) return OS32_ERR_NOSPC;
    u32 src = 0, dst = 0;
    int rc = api->gfx2_surface_create(a, 256, 224, GFX2_FMT_INDEX8, GFX2_POOL_VRAM,
                                      GFX2_USE_RENDER2D, &src);
    if (!rc) rc = api->gfx2_surface_create(a, W, H, fmt, GFX2_POOL_VRAM, GFX2_USE_RENDER2D, &dst);
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA,.dst=src,.data=(u32)buf,.pitch=256,.dw=256,.dh=ROWS};
    for (int y = 0; !rc && y < 224; y += ROWS) {
        for (int i = 0; i < 256 * ROWS; ++i)
            buf[i] = stretch_pixel(i % 256, y + i / 256);
        put.dy = y;
        rc = stretch_submit(a, gen, &put);
    }
    put.dst = dst;
    put.dw = W;
    put.pitch = W * cpp;
    for (int k = 0; !rc && k < 12; ++k) {
        int pair = k == 11, small = k && !pair;
        int sw = small ? 43 : 256, sh = small ? 37 : 224;
        int scale = small ? k : pair ? 1 : 2;
        GFX2_PalBlit p = {.h={GFX2_EXT_PAL_BLIT,sizeof(p)},
            .op={.op=GFX2_OP_STRETCH,.rop=GFX2_ROP_SRCCOPY,.src=src,.dst=dst,
                 .sx=3*small,.sy=5*small,.sw=sw,.sh=sh,.dx=4,.dy=4,.dw=sw*scale,.dh=sh*scale}};
        if (small) {
            p.op.flags = GFX2_F_CLIP;
            p.op.cx = 5; p.op.cy = 7;
            p.op.cw = p.op.dw - 2; p.op.ch = p.op.dh - 4;
        }
        memset(buf, 0xa5, W * ROWS * cpp);
        for (int y = 0; !rc && y < H; y += ROWS) {
            put.dy = y;
            rc = stretch_submit(a, gen, &put);
        }
        u32 start, end, hi, done, fence;
        for (int i = 0; i < 256; ++i) p.pal[i] = pal_color(i, 0);
        if (!rc) rc = api->sys_time_now(&start, &hi);
        if (!rc) rc = api->gfx2_extended(a, gen, &p.h);
        if (!rc && pair) {
            p.op.dx += 256;
            for (int i = 0; i < 256; ++i) p.pal[i] = pal_color(i, 1);
            rc = api->gfx2_extended(a, gen, &p.h);
        }
        if (!rc) rc = api->gfx2_submit(a, NULL, 0, gen, &done, &fence);
        if (!rc && fence) rc = api->gfx2_fence_wait(a, fence, 1000);
        if (!rc) rc = api->sys_time_now(&end, &hi);
        if (rc) break;
        GFX2_Op get = {.op=GFX2_OP_READBACK,.src=dst,.data=(u32)buf,.pitch=W*cpp,.sw=W,.sh=ROWS};
        int pixels = 0, guards = 0;
        for (int y = 0; !rc && y < H; y += ROWS) {
            get.sy = y;
            rc = stretch_submit(a, gen, &get);
            for (int i = 0; !rc && i < W * ROWS; ++i) {
                int x = i % W, row = y + i / W, second = pair && x >= 260;
                int dx = x - 4 - 256 * second, dy = row - 4;
                int inside = small ? x >= p.op.cx && x < p.op.cx + p.op.cw &&
                                     row >= p.op.cy && row < p.op.cy + p.op.ch :
                                     dx >= 0 && dx < p.op.dw && dy >= 0 && dy < p.op.dh;
                u32 got = cpp == 2 ? ((u16 *)buf)[i] : ((u32 *)buf)[i];
                u32 want = cpp == 2 ? 0xa5a5 : 0xa5a5a5a5;
                if (inside) {
                    int sx = p.op.sx + (2 * dx + 1) * sw / (2 * p.op.dw);
                    int sy = p.op.sy + (2 * dy + 1) * sh / (2 * p.op.dh);
                    u32 c = pal_color(stretch_pixel(sx, sy), second);
                    want = cpp == 2 ? ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) |
                                      ((c >> 3) & 31) : 0xff000000 | c;
                }
                if (got == want) continue;
                if (!detail[0]) snprintf(detail, sizeof(detail),
                    "gfxdiag palblit FAIL scale=%d (%d,%d) got=%08lx expected=%08lx\n",
                    scale, x, row, got, want);
                if (inside) ++pixels;
                else ++guards;
            }
        }
        if (!rc) results[k] = (struct pal_result){end - start, pixels, guards, 1};
    }
    if (dst && api->gfx2_surface_free(dst) && !rc) rc = 1;
    if (src && api->gfx2_surface_free(src) && !rc) rc = 1;
    free(buf);
    return rc;
}

static int palblit(u32 a, u32 gen)
{
    GFX2_ExtCaps caps;
    int rc = api->gfx2_ext_caps(a, gen, GFX2_EXT_PAL_BLIT, &caps);
    if (!rc && !caps.now_hw) rc = OS32_ERR_NOSYS;
    if (!rc) rc = pal_format(a, gen, GFX2_FMT_XRGB8888, pal_results[0]);
    if (!rc) rc = pal_format(a, gen, GFX2_FMT_RGB565, pal_results[1]);
    if (rc == OS32_ERR_NOSYS) strcpy(detail, "gfxdiag palblit FAIL not HW\n");
    return rc;
}

#include "gfxdiag_calc.h"

enum { GE_W = 32, GE_H = 24 };
static char ge_lines[3][96];
static const char *const ge_names[] = {"pattern", "key", "line"};

static int ge_draw(u32 a, u32 gen, u32 dst, int test, int cpp, u32 *pixels)
{
    static const u8 rows[2][8] = {{0x81,0x42,0x24,0x18,0x10,0x20,0x40,0x80},
                                  {1,3,7,15,31,63,127,255}};
    GFX2_Op fill = {.op=GFX2_OP_FILL, .dst=dst, .dw=GE_W, .dh=GE_H,
                    .rop=GFX2_ROP_PATCOPY, .fg.v=37};
    GFX2_Op ops[6] = {fill};
    u32 n = 1, done = 0, fence = 0;
    if (test == 0) {
        GFX2_Op pat = {.op=GFX2_OP_SET_PATTERN, .data=(u32)rows[0], .fg.v=201, .bg.v=68};
        fill.flags = GFX2_F_PAT;
        fill.fg.v = 0;
        ops[n++] = pat;
        ops[n++] = fill;
        pat.data = (u32)rows[1];
        pat.bg.x = GFX2_CX_TRANSPARENT;
        pat.fg.v = 107;
        fill.flags |= GFX2_F_CLIP;
        fill.cx = 3; fill.cy = 5; fill.cw = 21; fill.ch = 13;
        ops[n++] = pat;
        ops[n++] = fill;
    } else if (test == 1) {
        fill.dw = 8;
        fill.fg.v = 7;
        ops[n++] = fill;
        fill.dx = 8;
        fill.fg.v = 201;
        ops[n++] = fill;
        ops[n++] = (GFX2_Op){.op=GFX2_OP_COPY, .src=dst, .dst=dst, .dx=16,
            .sw=16, .dw=16, .sh=GE_H, .dh=GE_H, .rop=GFX2_ROP_SRCCOPY,
            .flags=GFX2_F_SRCKEY, .skey={.v=7, .x=7}};
    } else {
        ops[n++] = (GFX2_Op){.op=GFX2_OP_LINE, .dst=dst, .dx=-485, .dy=-10, .sx=530, .sy=35,
            .flags=GFX2_F_CLIP, .cx=3, .cy=2, .cw=25, .ch=20, .rop=GFX2_ROP_PATCOPY, .fg.v=201};
    }
    ops[n++] = (GFX2_Op){.op=GFX2_OP_READBACK, .src=dst, .sw=GE_W, .sh=GE_H,
                         .pitch=GE_W*cpp, .data=(u32)pixels};
    int rc = api->gfx2_submit(a, ops, n, gen, &done, &fence);
    if (!rc && fence) rc = api->gfx2_fence_wait(a, fence, 1000);
    return rc ? rc : done != n;
}

static u32 ge_pixel(const u32 *p, int i, int cpp)
{
    if (cpp == 1) return ((const u8 *)p)[i];
    if (cpp == 4) return p[i];
    u16 v;
    __builtin_memcpy(&v, (const u8 *)p + 2*i, 2);
    return v;
}

static int ge(u32 a, u32 gen, u32 fmt)
{
    static u32 got[GE_W*GE_H], want[GE_W*GE_H];
    int cpp = fmt == GFX2_FMT_INDEX8 ? 1 : fmt == GFX2_FMT_RGB565 ? 2 : 4;
    stage = "surface";
    u32 draw, ref;
    int rc = api->gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw);
    if (!rc) rc = api->gfx2_surface_create(a, GE_W, GE_H, fmt, GFX2_POOL_SYSMEM, GFX2_USE_RENDER2D, &ref);
    if (rc) return rc;
    int failed = 0;
    for (int k = 0; k < 3; ++k) {
        char *line = ge_lines[k];
        rc = ge_draw(a, gen, draw, k, cpp, got);
        if (!rc) rc = ge_draw(a, gen, ref, k, cpp, want);
        if (rc) {
            snprintf(line, sizeof(ge_lines[k]), "ge %s FAIL rc=%d\n", ge_names[k], rc);
            failed = 1;
            continue;
        }
        int i = 0;
        while (i < GE_W*GE_H*cpp/4 && got[i] == want[i]) ++i;
        i *= 4/cpp;
        if (i == GE_W*GE_H) {
            snprintf(line, sizeof(ge_lines[k]), "ge %s PASS\n", ge_names[k]);
            continue;
        }
        /* Only the first differing word needs individual pixel values. */
        while (ge_pixel(got, i, cpp) == ge_pixel(want, i, cpp)) ++i;
        snprintf(line, sizeof(ge_lines[k]), "ge %s FAIL x=%d y=%d got=%lx want=%lx\n",
                 ge_names[k], i%GE_W, i/GE_W, (unsigned long)ge_pixel(got, i, cpp),
                 (unsigned long)ge_pixel(want, i, cpp));
        failed = 1;
    }
    rc = api->gfx2_surface_free(ref);
    return rc ? rc : failed;
}

static int run(GX *g, const char *item)
{
    stage = "adapter";
    int count = api->gfx2_adapter_count();
    for (int a = 0; a < count; a++) {
        GFX2_AdapterInfo info;
        GFX2_SessionInfo session;
        GFX2_HeadInfo head;
        int rc = api->gfx2_adapter_info(a, &info);
        if (rc) return rc;
        if (!(info.flags & GFX2_AF_ACTIVE)) continue;
        if (!strcmp(item, "3d")) return check_3d(g, info.driver);
        if (!strcmp(item, "dev")) return device(a);
        rc = api->gfx2_session_info(a, &session);
        if (!rc && !strcmp(item, "ge")) return ge(a, session.adapter_gen, session.transfer_fmt);
        if (!rc && !strcmp(item, "calc")) return calc_run(g, a, session.adapter_gen);
        if (!rc && !strcmp(item, "palblit")) return palblit(a, session.adapter_gen);
        if (!rc && !strcmp(item, "stretch8")) return stretch8(a, session.adapter_gen);
        if (!rc && !strcmp(item, "video")) return video(g, a, session.colors);
        if (!rc) rc = api->gfx2_head_info(a, 0, &head);
        if (rc) return rc;
        if (!strcmp(item, "overlay")) {
            u32 ag;
            rc = api->gfx2_adapter_gen(a, &ag);
            return rc ? rc : overlay_run(g, a, ag, head.w, head.h, info.driver, session.colors, &overlay);
        }
        if (!strcmp(item, "scroll")) return scroll(g, info.driver, head.w, head.h);
        if (session.transfer_fmt != GFX2_FMT_INDEX8) return 1;
        if (!strcmp(item, "mode")) return mode(g, a, session.display_fmt, head.mode_id);
        if (!strcmp(item, "surface") || !strcmp(item, "rotate"))
            return surface(g, !strcmp(item, "rotate"));
        return display(g, a, &head, !strcmp(item, "owner"));
    }
    return count < 0 ? count : 1;
}

int main(int argc, char **argv, KernelAPI *kernel)
{
    api = kernel;
    seconds = diag_option(kernel, &argc, argv, DIAG_SECONDS, DIAG_MODES);
    if (seconds <= 0) return 2;
    const char *item = argc > 1 ? argv[1] : "display";
    if (argc == 8 && !strcmp(item, "child")) return child(argv + 2);
    if (!strcmp(item, "mpeg")) {
        static const char *const routes[] = {"cpu", "hw", "shader", "auto"};
        if (argc == 2) return mpegdiag(seconds, 3);
        if (argc == 3 && !strcmp(argv[2], "time")) return mpeg_time();
        for (int i = 0; argc == 3 && i < 4; ++i)
            if (!strcmp(argv[2], routes[i])) return mpegdiag(seconds, i);
        print("Usage: gfxdiag mpeg [auto|hw|shader|cpu|time] [-t seconds]\n");
        return 2;
    }
    if (!strcmp(item, "legacy") && (argc == 2 || (argc == 3 && !strcmp(argv[2], "step")))) {
        const char *where;
        int height;
        int rc = gfxdiag_legacy(api, argc == 3, seconds, &where, &height);
        if (rc == OS32_ERR_NOSYS) print("gfxdiag legacy NOSYS\n");
        else if (rc && where) {
            char line[64];
            snprintf(line, sizeof(line), "gfxdiag legacy FAIL %s h=%d rc=%d\n", where, height, rc);
            print(line);
        } else print(rc ? "gfxdiag legacy FAIL\n" : "gfxdiag legacy OK\n");
        return !!rc;
    }
    int is_video = !strcmp(item, "video");
    int is_overlay = !strcmp(item, "overlay");
    if (argc > 2 || (!is_overlay && !is_video && strcmp(item, "ge") && strcmp(item, "dev") && strcmp(item, "3d") && strcmp(item, "display") && strcmp(item, "owner") &&
                     strcmp(item, "surface") && strcmp(item, "mode") && strcmp(item, "rotate") &&
                     strcmp(item, "scroll") && strcmp(item, "stretch8") && strcmp(item, "palblit") && strcmp(item, "calc"))) {
        print("Usage: gfxdiag [display|owner|ge|surface|stretch8|palblit|calc|mode|rotate|video|overlay|mpeg|3d|dev|scroll|legacy [step]] [-t seconds]\n");
        return 2;
    }
    GX *g;
    int rc = gfx2_draw_enter(0, &g);
    if (!rc) {
        rc = diag_index8(g);
        if (!rc) rc = run(g, item);
        int close_rc = gfx2_draw_close(g);
        if (!rc) { stage = "close"; rc = close_rc; }
    }
    char line[64];
    if (!strcmp(item, "ge")) {
        for (int i = 0; i < 3; ++i) {
            if (!ge_lines[i][0])
                snprintf(ge_lines[i], sizeof(ge_lines[i]), "ge %s FAIL %s rc=%d\n", ge_names[i], stage, rc);
            int len = strlen(ge_lines[i]);
            if (api->sys_write(1, ge_lines[i], len) != len) return 1;
        }
        if (rc && !strcmp(stage, "close")) {
            int len = snprintf(line, sizeof(line), "ge FAIL close rc=%d\n", rc);
            api->sys_write(1, line, len);
        }
        return !!rc;
    }
    if (is_video && video_hw >= 0) {
        snprintf(line, sizeof(line), "gfxdiag video caps hw=%d\n", video_hw);
        print(line);
    }
    for (int i = 0; i < 4 && overlay.lines[i][0]; i++) print(overlay.lines[i]);
    if (driver_line[0]) print(driver_line);
    for (int i = 0; i < 2; ++i) if (volume_line[i][0]) print(volume_line[i]);
    for (int i = 0; i < calc_count; ++i) print(calc_lines[i]);
    for (int i = 0; i < STRETCH_MAX_SCALE - 1 && stretch_lines[i][0]; ++i) print(stretch_lines[i]);
    if (pal_results[0][0].done) print("gfxdiag palblit: px/g = pixel_errors/guard_errors\n");
    print_pal("XRGB8888", pal_results[0]);
    print_pal("RGB565", pal_results[1]);
    if (properties[0]) print(properties);
    if (detail[0]) { print(detail); return 1; }
    if (rc && (is_video || is_overlay)) snprintf(line, sizeof(line), "gfxdiag %s FAIL %s rc=%d\n", item, stage, rc);
    else if (rc) snprintf(line, sizeof(line), "gfxdiag %s FAIL rc=%d\n", item, rc);
    else snprintf(line, sizeof(line), "gfxdiag %s OK\n", item);
    print(line);
    return !!rc;
}
