/* D6 §4. Shared by the command and the standalone C diagnostic. */
#include "os32_gfx2_mpeg.h"
#include "../lib/rt/diag_wait.h"
#include <stdio.h>
#include <string.h>

extern KernelAPI *kapi;

enum mpeg_case {
    LEVEL_DC, INTER, EVEN_DC, SIGNED_AC, HALF_PEL, FIELD_SPLIT, DUAL_PRIME,
    CB_I420, CB_YV12, CB_NV12, YUV422, EMPTY, WIDE32, MPEG_COUNT
};

static const struct {
    const char *name;
    int fmt, w, h, refs, pred, stage;
} mpeg_cases[] = {
    {"level-dc",      3,16,16,0,0,0},
    {"dequant-inter", 5,16,16,1,1,1},
    {"dequant-even",  3,16,16,1,1,1},
    {"signed-ac",     5,16,16,1,1,1},
    {"half-pel",      3,16,16,2,1,2},
    {"field-split",   3,16,32,1,3,2},
    {"dual-prime",    3,16,32,1,4,2},
    {"cb-i420",       3,32,32,0,0,0},
    {"cb-yv12",       4,32,32,0,0,0},
    {"cb-nv12",       5,32,32,0,0,0},
    {"yuv422",        1,16,16,0,0,0},
    {"empty",         3, 1, 1,0,1,2},
    {"wide32",        3,32,16,1,1,2},
};

static u8 mpeg_byte(int i, int f, int p, int r, int x, int verify)
{
    static const u8 ac[] = {89,90,94,98,102,106,110,111};
    if (f) {
        if (i == FIELD_SPLIT) return p == 1 && x < 8 ? r*8+x : 0xa5;
        if (p || x >= mpeg_cases[i].w) return 0xa5;
        if (i == HALF_PEL) return f == 2 ? 2 : (x == 1 && r == 1);
        if (i == DUAL_PRIME) return 40;
        if (i == WIDE32) return x == 16 ? 19 : x == 17 ? 83 : 7;
        return 100;
    }
    if (i == DUAL_PRIME && !p && !(r & 1) && x < 16) return 60+r;
    if (!verify) return 0xa5;
    int w = !p || i == CB_NV12 ? mpeg_cases[i].w : mpeg_cases[i].w / 2;
    if (x >= w) return 0xa5;
    if (i == LEVEL_DC) return 128;
    if (i >= CB_I420 && i <= CB_NV12 && r >= (p ? 8 : 16) && x >= w/2) return 128;
    if (i == FIELD_SPLIT && p == 1 && !(r & 1))
        return r < 8 ? (r+1)*8+x : r*8+(x < 7 ? x+1 : 7);
    if (p) return 0xa5;
    if (i == DUAL_PRIME && (r & 1)) return 50+r/2;
    if (i == WIDE32 && x >= 16) return x == 16 ? 83 : 7;
    if (i == INTER) return r >= 8 ? 100 : x < 8 ? 101 : 99;
    if (i == EVEN_DC) return r < 8 && x < 8 ? 101 : 100;
    if (i == SIGNED_AC) return r < 8 && x < 8 ? ac[x] : 100;
    if (i == HALF_PEL) return 1;
    return 0xa5;
}

struct mpeg_result { int pass, rc, at; };

static int mpeg_diag_planes(int i, int f, GFX2_VideoFrame *frame, int verify, int *at)
{
    int offset = 0, mismatch = 0;
    for (int p = 0; p < 3 && frame->p[p].sid; ++p) {
        u32 pitch, sid = frame->p[p].sid;
        void *va;
        int rc = kapi->gfx2_lock(sid, verify ? GFX2_LOCK_READONLY : 0, &va, &pitch);
        if (rc) return rc;
        u8 *ptr = va;
        int rows = p ? (frame->h+1)/2 : frame->h;
        for (int r = 0; r < rows; ++r)
            for (u32 x = 0; x < pitch; ++x, ++ptr, ++offset) {
                u8 value = mpeg_byte(i, f, p, r, x, verify);
                if (!verify) *ptr = value;
                else if (*ptr != value && !mismatch) { *at = offset; mismatch = 1; }
            }
        kapi->gfx2_unlock(sid);
    }
    return mismatch;
}

static void mpeg_test(GX *g, GXSurface *screen, int i, u32 a, u32 ag, struct mpeg_result *res)
{
    GFX2_VideoAllocation frames[3];
    GFX2_MpegMacroblock c = {.h = {GFX2_EXT_MPEG_BLOCK, sizeof(c)},
                        .pred = mpeg_cases[i].pred, .stage = mpeg_cases[i].stage};
    GFX2_ExtCaps caps;
    res->rc = kapi->gfx2_ext_caps(a, ag, GFX2_EXT_MPEG_BLOCK, &caps);
    if (res->rc) return;
    u32 pool = caps.now_hw ? GFX2_POOL_VRAM : GFX2_POOL_SYSMEM;
    int n = 0;
    for (; n <= mpeg_cases[i].refs; ++n) {
        res->rc = gfx2_video_create(a, ag, mpeg_cases[i].fmt, mpeg_cases[i].w,
                                    mpeg_cases[i].h, pool, &frames[n]);
        if (res->rc) goto done;
    }
    for (int f = 0; f < n; ++f) {
        res->rc = mpeg_diag_planes(i, f, &frames[f].frame, 0, &res->at);
        if (res->rc) goto done;
        if (f) c.src[f-1] = frames[f].frame;
    }
    c.dst = frames[0].frame;
    if (n > 1) c.tap[0][0].ref = 1;
    if (!c.stage) {
        c.scale = 2;
        memset(c.matrix, 16, sizeof(c.matrix));
        c.cbp = 63;
        for (int b = 0; b < 6; ++b) c.coeff[b][0] = 1024;
    } else {
        c.cbp = i == INTER ? 48 : c.stage == 1 ? 32 : 0;
        c.h.bytes = 340 + (i == INTER ? 256 : c.cbp ? 128 : 0);
    }
    if (i == INTER || i == EVEN_DC) c.coeff[0][0] = i == INTER ? 9 : 8;
    if (i == SIGNED_AC) c.coeff[0][1] = -65;
    if (i == INTER) c.coeff[1][0] = -9;
    if (i == HALF_PEL) c.tap[0][0].dx = c.tap[0][0].dy = 1;
    if (i == HALF_PEL || i == DUAL_PRIME) c.tap[0][1].ref = 2;
    if (i == FIELD_SPLIT || i == DUAL_PRIME) {
        c.picture = i == FIELD_SPLIT ? 1 : 2;
        c.dct = c.tap[0][0].parity = 1;
        if (i == FIELD_SPLIT) {
            c.tap[1][0] = (GFX2_MpegTap){1,0,4,0};
        } else c.src[1] = c.dst;
    }
    if (i >= CB_I420 && i <= CB_NV12) c.mbx = c.mby = 1;
    if (i == WIDE32) { c.mbx = 1; c.tap[0][0].dx = 2; }

    const GFX2_MpegMacroblock *mb = &c;
    res->rc = gfx2_mpeg_macroblocks(g, &mb, 1);
    if (i == EMPTY ? res->rc != OS32_ERR_INVAL :
        i == YUV422 ? res->rc != OS32_ERR_NOSYS :
        res->rc != GFX2_HOW_SW && res->rc != GFX2_HOW_HW) goto done;
    if (mpeg_diag_planes(i, 0, &c.dst, 1, &res->at)) goto done;
    if (i == WIDE32) {
        GFX2_VideoBlitArgs b = {.f = c.dst, .src = {0,0,17,16},
            .target = {8,8,17,16}, .op = GFX2_VIDEO_OP_CONVERT};
        if (gfx2_video_blit(g, screen, &b) < 0) { res->at = -1; goto done; }
        if (gfx2_draw_present(g, &b.target) < 0) { res->at = -2; goto done; }
    }
    res->pass = 1;
done:
    while (n) gfx2_video_free(a, ag, &frames[--n]);
}

enum nv_case {
    NV_INTRA, NV_INTRA_FIELD, NV_HALF, NV_B, NV_FIELD_DCT, NV_FIELD,
    NV_SPLIT, NV_DUAL, NV_DUAL_TOP, NV_DUAL_BOTTOM, NV_SECOND, NV_COUNT
};

static const struct {
    const char *name;
    int picture, pred;
} nv_cases[] = {
    {"intra", 0, 0}, {"intra-field", 1, 0}, {"half", 0, 1}, {"b", 0, 1},
    {"field-dct", 0, 2}, {"field", 1, 2}, {"16x8", 1, 3}, {"dual", 0, 4},
    {"dual-top", 1, 4}, {"dual-bottom", 2, 4}, {"second", 2, 2}
};

static int nv_fill(GFX2_VideoFrame *frame, int seed)
{
    for (int p = 0; p < 2; ++p) {
        void *va;
        u32 pitch, sid = frame->p[p].sid;
        int rc = kapi->gfx2_lock(sid, 0, &va, &pitch);
        if (rc) return rc;
        for (u32 y = 0; y < (frame->h >> p); ++y)
            for (u32 x = 0; x < pitch; ++x)
                ((u8 *)va)[y*pitch+x] = seed*71 + p*41 + y*13 + x*7;
        kapi->gfx2_unlock(sid);
    }
    return 0;
}

static int nv_diff(GFX2_VideoFrame *cpu, GFX2_VideoFrame *dst, int *diff)
{
    for (int p = 0; p < 2; ++p) {
        void *a, *b;
        u32 ap, bp, first = cpu->p[p].sid, second = dst->p[p].sid;
        int rc = kapi->gfx2_lock(first, GFX2_LOCK_READONLY, &a, &ap);
        if (rc) return rc;
        rc = kapi->gfx2_lock(second, GFX2_LOCK_READONLY, &b, &bp);
        if (!rc) {
            if (ap != bp) rc = OS32_ERR_INVAL;
            for (u32 j = 0; !rc && j < ap*(64 >> p); ++j) {
                int d = ((u8 *)a)[j] - ((u8 *)b)[j];
                if (d < 0) d = -d;
                if (d > *diff) *diff = d;
            }
            kapi->gfx2_unlock(second);
        }
        kapi->gfx2_unlock(first);
        if (rc) return rc;
    }
    return 0;
}

static void nv_test(GX *g, u32 a, u32 ag, int i, int route, struct mpeg_result *res)
{
    static GFX2_MpegMacroblock blocks[8];
    const GFX2_MpegMacroblock *mb[8];
    GFX2_VideoAllocation frames[4];
    GFX2_ExtCaps caps;
    int picture = nv_cases[i].picture, pred = nv_cases[i].pred;
    int count = picture ? 4 : 8;
    int refs = pred == GFX2_MPEG_PRED_FRAME ? 2 : pred && i != NV_SECOND;
    int n = 0;
    int rc = kapi->gfx2_ext_caps(a, ag, GFX2_EXT_MPEG_BLOCK, &caps);
    if (rc) goto done;
    for (; n < 2 + refs; ++n) {
        rc = gfx2_video_create(a, ag, GFX2_VIDEO_FMT_NV12, 32, 64,
                               caps.now_hw ? GFX2_POOL_VRAM : GFX2_POOL_SYSMEM, &frames[n]);
        if (rc) goto done;
    }
    for (int f = 0; f < n; ++f) {
        rc = nv_fill(&frames[f].frame, f < 2 ? 0 : f);
        if (rc) goto done;
    }
    memset(blocks, 0, sizeof(blocks));
    for (int j = 0; j < count; ++j) {
        GFX2_MpegMacroblock *c = &blocks[j];
        mb[j] = c;
        c->h = (GFX2_ExtHeader){GFX2_EXT_MPEG_BLOCK, pred ? 340 + 3*128 : sizeof(*c)};
        c->mbx = j % 2;
        c->mby = j / 2;
        c->picture = picture;
        c->dct = picture || i == NV_FIELD_DCT;
        c->pred = pred;
        c->stage = GFX2_MPEG_STAGE_DEQUANT;
        c->cbp = pred ? (j & 1 ? 0x16 : 0x29) : 63;
        for (int b = 0; b < (pred ? 3 : 6); ++b) {
            c->coeff[b][0] = (pred ? -48 : 700) + 17*b + 9*j;
            c->coeff[b][1] = -31;
        }
        if (j == 3) {
            c->stage = GFX2_MPEG_STAGE_LEVEL;
            c->scale = 2;
            memset(c->matrix, 16, sizeof(c->matrix));
        } else if (pred && j == 2) {
            c->stage = GFX2_MPEG_STAGE_ZERO;
            c->cbp = 0;
            c->h.bytes = 340;
        }
        for (int f = 0; f < refs; ++f) c->src[f] = frames[2+f].frame;
        if (!pred) continue;
        /* 絵の外を読むと装置は断る。動きは内へ向ける。 */
        int sx = c->mbx ? -1 : 1, sy = c->mby < count/4 ? 1 : -1;
        int parts = i == NV_SPLIT || i == NV_FIELD_DCT || i == NV_DUAL ? 2 : 1;
        for (int k = 0; k < parts; ++k) {
            int parity = picture ? picture-1 : k;
            c->tap[k][0] = (GFX2_MpegTap){1, parity, 3*sx, 5*sy};
            if (i == NV_SECOND) c->tap[k][0].parity = 0;
            if (i == NV_SPLIT) c->tap[k][0].parity = k;
            if (pred == GFX2_MPEG_PRED_DUAL_PRIME)
                c->tap[k][1] = (GFX2_MpegTap){i == NV_DUAL_BOTTOM ? 2 : 1, parity^1, sx, sy};
            if (refs == 2) {
                GFX2_MpegTap back = {2, 0, sx, 3*sy};
                c->tap[k][i == NV_B && (j & 1) ? 0 : 1] = back;
            }
        }
    }
    int pair = i == NV_DUAL_BOTTOM || i == NV_SECOND;
    int first = GFX2_HOW_HW;
    for (int f = 0; f < 2; ++f) {
        for (int j = 0; j < count; ++j) {
            blocks[j].dst = frames[f].frame;
            if (!pair) continue;
            blocks[j].src[i == NV_DUAL_BOTTOM] = frames[f].frame;
            GFX2_MpegMacroblock *c = &blocks[count+j];
            mb[count+j] = c;
            *c = (GFX2_MpegMacroblock){
                .h = {GFX2_EXT_MPEG_BLOCK, sizeof(*c)}, .dst = frames[f].frame,
                .mbx = blocks[j].mbx, .mby = blocks[j].mby,
                .picture = GFX2_MPEG_PICTURE_TOP, .dct = 1,
                .stage = GFX2_MPEG_STAGE_DEQUANT, .cbp = 63};
            for (int b = 0; b < 6; ++b) c->coeff[b][0] = 512 + 192*j + 32*b;
        }
        gfx2_mpeg_route(f ? route : 0);
        if (pair) {
            rc = gfx2_mpeg_macroblocks(g, mb + count, count);
            if (rc < 0) goto done;
            if (f) first = rc;
        }
        rc = gfx2_mpeg_macroblocks(g, mb, count);
        if (rc != GFX2_HOW_SW && rc != GFX2_HOW_HW) goto done;
    }
    res->rc = first == GFX2_HOW_SW ? first : rc;
    rc = nv_diff(&frames[0].frame, &frames[1].frame, &res->at);
    res->pass = !rc && res->at <= (route == 1 || route == 3);
done:
    if (rc) res->rc = rc;
    while (n) gfx2_video_free(a, ag, &frames[--n]);
}

static int mpegdiag_run(GX *g, GXSurface *screen, int seconds, int route)
{
    const char *device = route == 2 ? " mpeg=shader" : " mpeg=hw";
    enum { TOTAL = MPEG_COUNT + NV_COUNT };
    struct mpeg_result results[TOTAL] = {0};
    gfx2_mpeg_route(route);
    int count = kapi->gfx2_adapter_count(), passed = 0, skipped = 0;
    u32 ag;
    for (int a = 0; a < count; ++a) {
        GFX2_AdapterInfo info;
        if (kapi->gfx2_adapter_info(a, &info) || !(info.flags & GFX2_AF_ACTIVE)) continue;
        if (kapi->gfx2_adapter_gen(a, &ag) ||
            gfx2_draw_fill(screen, (GXRect){0,0,8,8}, (GXColor){GX_COLOR_INDEX,1})) break;
        for (int i = 0; i < MPEG_COUNT; ++i) {
            mpeg_test(g, screen, i, a, ag, &results[i]);
            passed += results[i].pass;
        }
        for (int i = 0; i < NV_COUNT; ++i) {
            struct mpeg_result *r = &results[MPEG_COUNT+i];
            nv_test(g, a, ag, i, route, r);
            if (r->pass && route && r->rc == GFX2_HOW_SW) ++skipped; /* 指定の道でない */
            else passed += r->pass;
        }
        break;
    }
    gfx2_mpeg_route(3);
    int ok = passed + skipped == TOTAL;
    if (ok) diag_wait_key(kapi, seconds);
    gfx2_draw_close(g);
    char line[80];
    for (int i = 0; i < MPEG_COUNT; ++i) {
        struct mpeg_result r = results[i];
        const char *end = i % 2 || i == MPEG_COUNT-1 ? "\n" : "  ";
        if (r.pass)
            snprintf(line, sizeof(line), "mpeg %s: PASS%s%s", mpeg_cases[i].name,
                     r.rc == GFX2_HOW_HW ? device : r.rc == GFX2_HOW_SW ? " mpeg=sw" : "", end);
        else snprintf(line, sizeof(line), "mpeg %s: FAIL rc=%d at=%d%s",
                 mpeg_cases[i].name, r.rc, r.at, end);
        print(line);
    }
    for (int i = 0; i < NV_COUNT; ++i) {
        struct mpeg_result r = results[MPEG_COUNT+i];
        if (r.rc == GFX2_HOW_SW || r.rc == GFX2_HOW_HW)
            snprintf(line, sizeof(line), "mpeg nv12-%s: %s%s diff=%d\n", nv_cases[i].name,
                     !r.pass ? "FAIL" : route && r.rc == GFX2_HOW_SW ? "SKIP" : "PASS",
                     r.rc == GFX2_HOW_HW ? device : " mpeg=sw", r.at);
        else snprintf(line, sizeof(line), "mpeg nv12-%s: FAIL rc=%d\n", nv_cases[i].name, r.rc);
        print(line);
    }
    snprintf(line, sizeof(line), "mpegdiag: pixels %s %d/%d skip=%d\n", ok ? "PASS" : "FAIL",
             passed, TOTAL, skipped);
    print(line);
    /* hw・shader を名指しした時は、CPU が解いた場面があれば失敗。 */
    return !ok || (skipped && (route == 1 || route == 2));
}

static int mpeg_enter(GX **g)
{
    int rc = gfx2_draw_enter(0, g);
    if (rc) {
        char line[64];
        snprintf(line, sizeof(line), "mpegdiag: FAIL gfx2_draw_enter rc=%d\n", rc);
        print(line);
        return 1;
    }
    return 0;
}

static int mpegdiag(int seconds, int route)
{
    GX *g;
    GXSurface *screen;
    if (mpeg_enter(&g)) return 1;
    gfx2_draw_screen(g, &screen);
    return mpegdiag_run(g, screen, seconds, route);
}
