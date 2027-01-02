#include "gfx2_trident_draw.c"
#include "trident_ge_fake.h"
#include "sys/dev/video/trident/trident_draw.h"
#include "gfx2_sw.h"

#include <stdarg.h>
#define submit ge_submit
/* Ra266 S1–S5, S7: compare the actual DRAW route with a SYSMEM reference. */
#include "os32api.h"
#include "os32_gfx2_draw.h"
#include <string.h>

#define WIDTH 640
#define HEIGHT 480
enum { PASS, FAIL, SKIP };
static union pixels {
    u8 index[WIDTH * HEIGHT];
    u16 rgb[WIDTH * HEIGHT];
} want, got;
static int cpp = 1;

static u16 pixel(const union pixels *p, int i)
{
    return cpp == 2 ? p->rgb[i] : p->index[i];
}

static int submit(KernelAPI *api, u32 a, u32 gen, GFX2_Op op)
{
    u32 done, fence;
    return api->gfx2_submit(a, &op, 1, gen, &done, &fence) || done != 1;
}

static int pair(KernelAPI *api, u32 a, u32 gen, u32 ref, GFX2_Op op)
{
    u32 how;
    if (api->gfx2_check_actual(a, gen, &op, &how)) return FAIL;
    if (how != GFX2_HOW_HW) {
        api->kprintf(7, op.flags & GFX2_F_SRCKEY ? "DRAW key SKIP how=%u\n" :
                     "DRAW SKIP how=%u\n", how);
        return SKIP;
    }
    if (submit(api, a, gen, op)) return FAIL;
    if (op.op == GFX2_OP_COPY) op.src = ref;
    op.dst = ref;
    return submit(api, a, gen, op);
}

static u16 seed_pixel(int i, int oct)
{
    u16 value = i*13 + oct*31;
    return cpp == 2 ? value : (u8)value;
}

/* Both coordinates fit in three digits (640x480). */
static char *number(char *p, int v)
{
    if (v >= 100) *p++ = '0' + v/100;
    if (v >= 10) *p++ = '0' + v/10%10;
    *p++ = '0' + v%10;
    return p;
}

static void trace_line(KernelAPI *api, const GFX2_Op *op, int w, int h, int id, int oct, int diff)
{
    int major = (oct & 1 ? op->ch : op->cw) - 1;
    int minor = (oct & 1 ? op->cw : op->ch) - 1;
    char steps[5 + 16*5 + 1] = "";
    if (op->rop == GFX2_ROP_PATCOPY) {
        int dx = oct & 2 ? -1 : 1, dy = oct & 4 ? -w : w;
        int along = oct & 1 ? dy : dx, across = oct & 1 ? dx : dy;
        int start = op->dy*w + op->dx;
        int prev = 0, count = 0;
        char *p = steps;
        for (int k = 0; k < major && count < 16; ++k) {
            int pos = -1, fallback = -1;
            int ideal = (k*minor + (major-1)/2)/major;
            for (int j = 0; j < (oct & 1 ? w : h); ++j) {
                int i = start + k*along + j*across;
                if (pixel(&got, i) != op->fg.v) continue;
                /* Only fill a missing hit with a unique unchanged fg near the ideal line. */
                if (seed_pixel(i, oct) == pixel(&got, i)) {
                    if (j >= ideal-1 && j <= ideal+1)
                        fallback = fallback == -1 ? j : -2;
                } else if (pos == -1) pos = j;
                else { pos = -2; break; }
            }
            if (pos == -1) pos = fallback;
            if (pos >= 0 && pos <= prev) {
                prev = pos;
                continue;
            }
            if (p != steps) *p++ = ',';
            if (!k && pos > 0) {
                *p++ = '@';
                p = number(p, pos);
            } else {
                p = number(p, k);
                if (pos < 0) *p++ = '?';
                ++count;
            }
            if (pos >= 0) prev = pos;
        }
        *p = 0;
    }
    api->kprintf(7, "DRAW line case=%d major=%d minor=%d oct=%d diff=%d%s%s\n",
                 id, major, minor, oct, diff, op->rop == GFX2_ROP_PATCOPY ? " steps=" : "", steps);
}

static int exercise(KernelAPI *api, u32 a, u32 gen, u32 draw, u32 ref, int w, int h, const char *fn)
{
    static const u8 rops[] = {
        0x00,0xa0,0x50,0xf0,0x0a,0xaa,0x5a,0xfa,
        0x05,0xa5,0x55,0xf5,0x0f,0xaf,0x5f,0xff
    };
    GFX2_Op read = {.op=GFX2_OP_READBACK, .sw=w, .sh=h, .pitch=w*cpp};
    GFX2_Op full = {.op=GFX2_OP_FILL, .dst=draw, .dw=w, .dh=h, .rop=0xaa};
    u32 white = cpp == 2 ? 0xffff : 0xff;
    u32 scale = cpp == 2 ? 257 : 1;
    int line = !strcmp(fn, "line");
    int bad = 0, ran = 0;
    int key = !strcmp(fn, "key");
    int cases = key ? 3 : line ? 20 : 16;
    for (int c = 0; c < cases; ++c) {
        for (int n = 0; n < 8; ++n) {
            u32 color = (0x35 + c*17)*scale;
            for (int i = 0; i < w*h; ++i) {
                u16 v = key && (i%w + i/w + n)%3 == 0 ? color : seed_pixel(i, n);
                if (cpp == 2) want.rgb[i] = v;
                else want.index[i] = v;
            }
            GFX2_Op seed = {.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=w, .dh=h,
                            .pitch=w*cpp, .data=(u32)&want};
            if (submit(api, a, gen, seed)) return FAIL;
            seed.dst = ref;
            if (submit(api, a, gen, seed)) return FAIL;
            GFX2_Op op = {.op=GFX2_OP_FILL, .dst=draw, .dx=3+n, .dy=5,
                .dw=w-16, .dh=h-9, .rop=rops[c & 15], .fg.v=((0x53+n*27) & 255)*scale};
            if (line) {
                /* Start on a screen corner. Both endpoints touch clip edges. */
                static const int minor[] = {7, 14, 23};
                int m = minor[c % 3];
                int major = c == 6 ? 29 : 28; /* Odd major: tells the chip's error order apart. */
                int x = n & 1 ? m : major, y = n & 1 ? major : m;
                if (c == 19) {
                    /* The 400-row mode needs coprime deltas for an error tie. */
                    x = n & 1 ? (h == 400 ? 299 : 300) : w-1;
                    y = n & 1 || h != 400 ? h-1 : h-2;
                }
                int left = n & 2 ? w-1-x : 0, top = n & 4 ? h-1-y : 0;
                op = (GFX2_Op){.op=GFX2_OP_LINE, .dst=draw,
                    .dx=n & 2 ? w-1 : 0, .dy=n & 4 ? h-1 : 0,
                    .sx=n & 2 ? left : x, .sy=n & 4 ? top : y,
                    .rop=c < 3 || c == 19 ? GFX2_ROP_PATCOPY : rops[c-3],
                    .fg.v=c < 3 || c == 6 || c == 19 ? white : 0xb6*scale,
                    .flags=GFX2_F_CLIP, .cx=left, .cy=top, .cw=x+1, .ch=y+1};
            } else if (key) {
                /* Disjoint, rightward overlap, downward overlap. */
                int x = c == 0 ? w/2 : c == 1 ? 1 : 0, y = c == 2;
                int width = w-x;
                op = (GFX2_Op){.op=GFX2_OP_COPY, .src=draw, .dst=draw,
                    .dx=x, .dy=y, .sw=width, .dw=width, .sh=h-y, .dh=h-y,
                    .rop=GFX2_ROP_SRCCOPY, .flags=GFX2_F_SRCKEY,
                    .skey={.v=color, .x=color}};
                if (n >= 4) {
                    op.flags |= GFX2_F_CLIP;
                    op.cx=x+7; op.cy=y+5; op.cw=width-19; op.ch=h-y-11;
                }
            } else if (n == 0) {
                op.dx = 0; op.dy = 0; op.dw = w; op.dh = h; op.fg.v = white;
            } else if (n & 1) {
                op.flags = GFX2_F_CLIP;
                op.cx = 23; op.cy = 13; op.cw = w-41; op.ch = h-31;
            }
            int rc = pair(api, a, gen, ref, op);
            if (!rc) rc = pair(api, a, gen, ref, full);
            if (rc) return rc;
            read.src = ref; read.data = (u32)&want;
            if (submit(api, a, gen, read)) return FAIL;
            read.src = draw; read.data = (u32)&got;
            if (submit(api, a, gen, read)) return FAIL;
            if (line) {
                int diff = 0;
                for (int i = 0; i < w*h; ++i) diff += pixel(&want, i) != pixel(&got, i);
                if (diff) {
                    trace_line(api, &op, w, h, ran, n, diff);
                    ++bad;
                }
                ++ran;
                continue;
            }
            for (int i = 0; i < w*h; ++i) {
                if (pixel(&want, i) == pixel(&got, i)) continue;
                api->kprintf(7, "DRAW pixel fn=%s case=%d x=%d y=%d want=%u got=%u\n",
                             fn, c*8+n, i%w, i/w, pixel(&want, i), pixel(&got, i));
                return FAIL;
            }
        }
    }
    if (line) api->kprintf(7, "DRAW line cases=%d bad=%d\n", ran, bad);
    return bad ? FAIL : PASS;
}
#undef submit
static int reports, summary, slope;

static void capture(u8 attr, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (!strcmp(fmt, "DRAW line cases=%d bad=%d\n")) {
        if (va_arg(ap, int) != 160 || va_arg(ap, int) != reports) pc98_host_exit(55);
        ++summary;
    } else {
        if (strcmp(fmt, "DRAW line case=%d major=%d minor=%d oct=%d diff=%d%s%s\n"))
            pc98_host_exit(55);
        int id = va_arg(ap, int);
        int major = va_arg(ap, int);
        int minor = va_arg(ap, int);
        int oct = va_arg(ap, int);
        int diff = va_arg(ap, int);
        const char *label = va_arg(ap, const char *);
        const char *steps = va_arg(ap, char *);
        if (oct != id%8 || diff <= 0) pc98_host_exit(55);
        if (!reports && (id || major != 28 || minor != 7 || diff != 14 ||
                         strcmp(label, " steps=") || strcmp(steps, "2,6,10,14,18,22,26")))
            pc98_host_exit(55);
        if (id >= 24 && id < 152 && id/8 != 6 && (*label || *steps)) pc98_host_exit(55);
        if (id == 16) {
            const char *expected = ge_rule == GE_WIDE ?
                "1,3,4,5,6,7,9,10,11,12,13,15,16,17,18,20" :
                "1,2,4,5,6,7,8,10,11,12,13,14,16,17,18,19";
            if (strcmp(steps, expected)) pc98_host_exit(55);
            ++slope;
        }
        ++reports;
    }
    va_end(ap);
}

static void diagnostic(u32 a, u32 gen, u32 draw)
{
    static KernelAPI api = {.gfx2_submit=gfx2_submit, .gfx2_check_actual=gfx2_check_actual,
                            .kprintf=capture};
    u32 ref;
    reports = summary = slope = 0;
    enum { W = 384, H = 320 };
    if (gfx2_surface_create(a, W, H, cpp == 2 ? GFX2_FMT_RGB565 : GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &ref)) pc98_host_exit(55);
    ge_rule = TRI_RULE;
    int rc = exercise(&api, a, gen, draw, ref, W, H, "line");
    if (summary != 1 || slope != (ge_rule != GE_NORMAL) ||
        !!reports != (ge_rule != GE_NORMAL) || rc != (reports ? FAIL : PASS))
        pc98_host_exit(55);
    ge_rule = GE_NORMAL;
    /* An out-of-range color would be INVAL before it reaches the chip. */
    if (exercise(&api, a, gen, draw, ref, 64, 48, "fill")) pc98_host_exit(55);
    if (gfx2_surface_free(ref)) pc98_host_exit(55);
}

static void bounded(struct trident_device *d)
{
    if (d->vram.usable_bytes != TRI_FAKE_REAL_BYTES) pc98_host_exit(41);
    for (struct tri_vram_block *b = d->vram.blocks; b; b = b->next)
        if (b->off > TRI_FAKE_REAL_BYTES || b->bytes > TRI_FAKE_REAL_BYTES-b->off)
            pc98_host_exit(41);
}

static void issue(u32 a, u32 gen, GFX2_Op op)
{
    u32 done, fence;
    if (gfx2_submit(a, &op, 1, gen, &done, &fence) || done != 1) pc98_host_exit(42);
}

#include "../fail.h"

static void pattern_cases(u32 a, u32 gen, u32 draw)
{
    static const u8 rows[2][8] = {{1,2,4,8,16,32,64,128}, {3,7,15,31,63,127,255,0}};
    static const u32 colors[64] = {7, 5, 3};
    u32 ref, done, fence, pixels[2][32*24/2];
    FAIL_IF(gfx2_surface_create(a, 32, 24, cpp == 2 ? GFX2_FMT_RGB565 : GFX2_FMT_INDEX8,
                                GFX2_POOL_SYSMEM, GFX2_USE_RENDER2D, &ref), "GE pattern");
    for (int i = 0; i <= 8; ++i) {
        u32 before = ge_fills;
        for (int j = 0; j < 2; ++j) {
            u32 dst = j ? ref : draw;
            GFX2_Op ops[] = {
                {.op=GFX2_OP_SET_PATTERN, .data=(u32)rows[0], .fg.v=71, .bg.v=19},
                {.op=GFX2_OP_FILL, .dst=dst, .dw=32, .dh=24, .flags=GFX2_F_PAT, .rop=GFX2_ROP_PATCOPY},
                {.op=GFX2_OP_SET_PATTERN, .data=(u32)rows[1], .fg.v=152, .bg.x=GFX2_CX_TRANSPARENT},
                {.op=GFX2_OP_FILL, .dst=dst, .dw=32, .dh=24, .flags=GFX2_F_PAT|GFX2_F_CLIP,
                 .cx=i, .cy=i, .cw=16, .ch=16, .rop=GFX2_ROP_PATCOPY},
                {.op=GFX2_OP_READBACK, .src=dst, .sw=32, .sh=24, .pitch=32*cpp, .data=(u32)pixels[j]}
            };
            if (i == 8) ops[2] = (GFX2_Op){.op=GFX2_OP_SET_PATTERN, .flags=GFX2_F_PAT_COLOR,
                                            .data=(u32)colors};
            FAIL_IF(gfx2_submit(a, ops, 5, gen, &done, &fence) || done != 5, "GE pattern");
        }
        FAIL_IF(memcmp(pixels[0], pixels[1], 32*24*cpp) ||
                ge_fills - before != ((TRI_GE_TEST & 64) ? 2 - (i == 8) : 0), "GE pattern");
    }
    FAIL_IF(gfx2_surface_free(ref), "GE pattern");
}

static void key_cases(u32 a, u32 gen, u32 draw)
{
    u32 how, white = cpp == 2 ? 0xffff : 0xff;
    GFX2_Op op = {.op=GFX2_OP_COPY, .src=draw, .dst=draw, .dx=2,
                  .sw=2, .dw=2, .sh=1, .dh=1, .rop=GFX2_ROP_SRCCOPY,
                  .flags=GFX2_F_SRCKEY, .skey={.v=7, .x=8}};
    if (gfx2_check_actual(a, gen, &op, &how) || how != GFX2_HOW_SW) pc98_host_exit(43);
    for (u32 k = white; k <= white+1; ++k) {
        op.skey.v = op.skey.x = k;
        if (gfx2_check_actual(a, gen, &op, &how) || how != GFX2_HOW_SW) pc98_host_exit(43);
    }
    op.skey.v = op.skey.x = 0;
    op.flags = GFX2_F_DSTKEY;
    if (gfx2_check_actual(a, gen, &op, &how) || how != GFX2_HOW_SW) pc98_host_exit(43);
    op.flags = GFX2_F_SRCKEY;
    if (gfx2_check_actual(a, gen, &op, &how) ||
        how != (TRI_GE_TEST & 128 ? GFX2_HOW_HW : GFX2_HOW_SW)) pc98_host_exit(43);
    if (!(TRI_GE_TEST & 128)) return;

    /* A plain copy immediately after a keyed copy must write even zero. */
    u8 seed[] = {0,0,1,2,3,4,5,6};
    issue(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=4, .dh=1,
                             .pitch=4*cpp, .data=(u32)seed});
    issue(a, gen, op);
    op.flags = 0;
    issue(a, gen, op);
    issue(a, gen, (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw, .sx=2, .sw=2, .sh=1,
                             .pitch=2*cpp, .data=(u32)&got});
    if (memcmp(&got, seed, 2*cpp)) pc98_host_exit(57);

    static KernelAPI api = {.gfx2_submit=gfx2_submit, .gfx2_check_actual=gfx2_check_actual,
                            .kprintf=capture};
    u32 ref;
    if (gfx2_surface_create(a, 128, 64, cpp == 2 ? GFX2_FMT_RGB565 : GFX2_FMT_INDEX8,
                            GFX2_POOL_SYSMEM, GFX2_USE_RENDER2D, &ref) ||
        exercise(&api, a, gen, draw, ref, 128, 64, "key") ||
        gfx2_surface_free(ref)) pc98_host_exit(57);
}

static const struct native_ops *driver;
static u32 present_reads;

static int count_present(void *ctx, const struct gfx2_rect *r)
{
    u32 before = ge_reads;
    int rc = driver->present(ctx, r);
    present_reads += ge_reads - before;
    return rc;
}

static void copy_cases(u32 a, u32 gen, u32 draw)
{
    static const int delta[][2] = {{-2,0},{2,0},{0,-1},{0,1}};
    u8 expected[8][32], got[8][32];
    struct gfx2_view view = {.base=expected[0], .pitch=32, .w=32, .h=8, .fmt=GFX2_FMT_INDEX8};
    GFX2_Op op = {.op=GFX2_OP_COPY, .src=draw, .dst=draw, .sx=2, .sy=1,
                  .sw=28, .sh=6, .dw=28, .dh=6};
    u32 how;
    for (int k = 0; k < 16; ++k) {
        op.rop = k*0x11;
        for (int i = 0; i < 4; ++i) {
            op.dx = 2 + delta[i][0];
            op.dy = 1 + delta[i][1];
            op.flags = GFX2_F_CLIP;
            op.cx = 5; op.cy = 3; op.cw = 21; op.ch = 3;
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 32; ++x) expected[y][x] = x*17 + y*13 + k;
            issue(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=32, .dh=8,
                                     .pitch=32, .data=(u32)expected});
            if (gfx2_check_actual(a, gen, &op, &how) ||
                how != (TRI_GE_TEST >= 7 ? GFX2_HOW_HW : GFX2_HOW_SW)) pc98_host_exit(43);
            struct gfx2_exec ref = {.op=&op, .clip={5,3,21,3}, .sv=view, .dv=view,
                                    .plan.descending=i == 1 || i == 3};
            struct gfx2_rect changed;
            if (gfx2_sw_select(&ref)(&ref, &changed)) pc98_host_exit(42);
            issue(a, gen, op);
            issue(a, gen, (GFX2_Op){.op=GFX2_OP_READBACK, .src=draw, .sw=32, .sh=8,
                                     .pitch=32, .data=(u32)got});
            if (memcmp(got, expected, sizeof(got))) pc98_host_exit(50);
        }
    }
    op.rop = 0xca;
    if (gfx2_check_actual(a, gen, &op, &how) || how != GFX2_HOW_SW) pc98_host_exit(43);

    /* The last downward copy left YNEG set. Fill then present without a readback. */
    u32 h = resources.display.height;
    issue(a, gen, (GFX2_Op){.op=GFX2_OP_FILL, .dst=draw, .dw=640, .dh=h,
                             .rop=GFX2_ROP_PATCOPY, .fg.v=91});
    struct gfx2_binding *binding = &gfx2_active()->head[0].binding;
    driver = binding->ops;
    struct native_ops counted = *driver;
    counted.present = count_present;
    binding->ops = &counted;
    present_reads = ge_reads = transfers = ge_copies = 0;
    if (gfx2_present_draw(a, 0, 0, 0, 640, h)) pc98_host_exit(46);
    binding->ops = driver;
    if (TRI_GE_TEST >= 7) {
        if (ge_scan) pc98_host_exit(51);
        if (present_reads || transfers || ge_copies != 1) pc98_host_exit(52);
    } else if (ge_copies || !transfers || present_reads != (TRI_GE_TEST == 3 ? 160*h : 0))
        pc98_host_exit(52);
    if (ge_reads != present_reads) pc98_host_exit(53);
    for (u32 y = 0; y < h; ++y)
        for (int x = 0; x < 640; ++x) {
            if (trident_aperture[y*resources.display.pitch+x] != 91) pc98_host_exit(46);
        }
}

static void fill_cases(u32 a, u32 gen, u32 draw, u32 display)
{
    struct trident_device *d = diag->context;
    struct gfx2_binding *b = &gfx2_active()->head[0].binding;
    u8 expected[4][32], got[4][32];
    GFX2_Op seed = {.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=32, .dh=4,
                    .pitch=32, .data=(u32)expected};
    GFX2_Op read = {.op=GFX2_OP_READBACK, .src=draw, .sw=32, .sh=4,
                    .pitch=32, .data=(u32)got};
    GFX2_Op op = {.op=GFX2_OP_FILL, .dst=draw, .dx=1, .dy=0, .dw=27, .dh=4,
                  .flags=GFX2_F_CLIP, .cx=5, .cy=1, .cw=13, .ch=2, .fg.v=0xb6};
    struct gfx2_exec ref = {.op=&op, .clip={5,1,13,2},
        .dv={.base=expected[0], .pitch=32, .w=32, .h=4, .fmt=GFX2_FMT_INDEX8}};
    u32 how;
    for (int k = 0; k < 16; ++k) {
        op.rop = (k & 3)*5 + (k >> 2)*0x50;
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 32; ++x) expected[y][x] = x*17 + y*13 + k;
        issue(a, gen, seed);
        if (gfx2_check_actual(a, gen, &op, &how) ||
            how != (TRI_GE_TEST >= 3 ? GFX2_HOW_HW : GFX2_HOW_SW)) pc98_host_exit(43);
        struct gfx2_rect changed;
        if (gfx2_sw_select(&ref)(&ref, &changed)) pc98_host_exit(42);
        ge_reads = 0;
        issue(a, gen, op);
        issue(a, gen, read);
        if (memcmp(got, expected, sizeof(got))) pc98_host_exit(44);
        if (TRI_GE_TEST >= 3) {
            u32 reads = op.rop == GFX2_ROP_PATCOPY ? 0 : 8;
            if (!d->draw || ge_fills != k+1 || ge_solid != 0x4020 || ge_reads != reads) pc98_host_exit(45);
            bounded(d);
            for (u32 i = 0; i < reads; ++i)
                if (ge_offsets[i] != d->draw->v.off + (1+i/4)*1024 + 4 + (i%4)*4)
                    pc98_host_exit(45);
            issue(a, gen, read);
            if (ge_reads != reads) pc98_host_exit(45);
        } else if (d->draw || ge_fills || ge_reads) pc98_host_exit(43);
        if (gfx2_present_draw(a, 0, 0, 0, 32, 4)) pc98_host_exit(46);
        for (int y = 0; y < 4; ++y)
            if (memcmp(trident_aperture+y*resources.display.pitch, expected[y], 32))
                pc98_host_exit(46);
    }
    op.rop = GFX2_ROP_PATCOPY;
    op.fg.v = 256;
    if (gfx2_check_actual(a, gen, &op, &how) != OS32_ERR_INVAL) pc98_host_exit(47);
    copy_cases(a, gen, draw);
    if (TRI_GE_TEST < 3) return;
    op.fg.v = 33;
    issue(a, gen, op);
    u8 patch[] = {23, 37};
    issue(a, gen, (GFX2_Op){.op=GFX2_OP_HOSTDATA, .dst=draw, .dx=7, .dy=1,
                             .dw=2, .dh=1, .pitch=2, .data=(u32)patch});
    if (memcmp(d->draw->ram.kva+647, patch, 2) ||
        memcmp(trident_aperture+d->draw->v.off+1031, patch, 2)) pc98_host_exit(48);
    issue(a, gen, read);
    if (got[1][6] != 33 || got[1][9] != 33 || memcmp(got[1]+7, patch, 2))
        pc98_host_exit(48);
    op.fg.v = 59;
    issue(a, gen, op);
    struct layer_candidate previous = b->layers->current[0];
    b->layers->current[0] = (struct layer_candidate){
        .visible=1, .how=GFX2_HOW_HW, .box={6,1,1,1}};
    transfers = ge_copies = 0;
    if (gfx2_present_draw(a, 0, 5, 1, 13, 2) || ge_copies != (TRI_GE_TEST >= 7) || !transfers ||
        trident_aperture[1030] || trident_aperture[1031] != 59) pc98_host_exit(46);
    for (int x = 5; x < 18; ++x)
        if (trident_aperture[2*1024+x] != 59) pc98_host_exit(46);
    if (trident_aperture[2*1024+4] == 59 || trident_aperture[2*1024+18] == 59) pc98_host_exit(46);
    b->layers->current[0] = previous;
    if (layer_repaint(b->layers, &(GXRect){6,1,1,1})) pc98_host_exit(46);
    transfers = 0;
    if (!white_overlay(b->layers, 6, 1, trident_aperture+1030) ||
        !transfers || trident_aperture[1030] != 59) pc98_host_exit(46);

    /* A live diagnostic block leaves the old binding in place on BUSY. */
    struct tri_vram_block hold = {0};
    if (tri_vram_alloc(d, &hold, TRI_VRAM_2D, 1024, 1024)) pc98_host_exit(49);
    op.fg.v = 85;
    issue(a, gen, op);
    GFX2_ModeInfo m;
    if (gfx2_mode_get(a, 0, GFX2_FMT_RGB565, 0, &m) ||
        gfx2_mode_set(a, 0, 1, m.id, display) != OS32_ERR_BUSY ||
        d->draw || tri_vram_free(d, &hold)) pc98_host_exit(49);
    issue(a, gen, read);
    if (got[1][6] != 85) pc98_host_exit(49);
    issue(a, gen, op);
}

static void line_cases(u32 a, u32 gen, u32 draw)
{
    static const int lengths[] = {0, 1, 2, 29, 30};
    u8 expected[32][32], got[32][32];
    GFX2_Op seed = {.op=GFX2_OP_HOSTDATA, .dst=draw, .dw=32, .dh=32,
                    .pitch=32, .data=(u32)expected};
    GFX2_Op read = {.op=GFX2_OP_READBACK, .src=draw, .sw=32, .sh=32,
                    .pitch=32, .data=(u32)got};
    GFX2_Op op = {.op=GFX2_OP_LINE, .dst=draw, .flags=GFX2_F_CLIP,
                  .cx=1, .cy=1, .cw=30, .ch=30};
    struct gfx2_exec ref = {.op=&op, .clip={1,1,30,30},
        .dv={.base=expected[0], .pitch=32, .w=32, .h=32, .fmt=GFX2_FMT_INDEX8}};
    for (int dir = 0; dir < 12; ++dir) {
        int octant = dir - 4;
        bool diagonal = octant >= 0;
        for (int i = 0; i < (diagonal ? 6 : 5); ++i) {
            int len = diagonal ? 0 : lengths[i];
            if (!diagonal) {
                int step = dir & 1 ? -1 : 1;
                op.dx = op.dy = step < 0 ? 30 : 1;
                op.sx = op.dx + (dir < 2 ? step * len : 0);
                op.sy = op.dy + (dir < 2 ? 0 : step * len);
            } else {
                /* Three slopes, two clipped cases, then an odd major. */
                static const int minor[] = {7, 14, 23, 14, 14, 14};
                int major = i == 5 ? 29 : 28;
                int x = octant & 1 ? minor[i] : major, y = octant & 1 ? major : minor[i];
                op.dx = octant & 2 ? 30 : 1;
                op.dy = octant & 4 ? 30 : 1;
                op.sx = op.dx == 1 ? 1+x : 30-x;
                op.sy = op.dy == 1 ? 1+y : 30-y;
                if (i == 3) op.sx = op.dx == 1 ? 31 : 0;
                if (i == 4) op.dy = op.dy == 1 ? 0 : 31;
            }
            for (int k = 0; k < 16; ++k) {
                op.rop = (k & 3)*5 + (k >> 2)*0x50;
                op.fg.v = k == 12 ? 255 : 0xb6;
                memset(expected, 0x39, sizeof(expected));
                issue(a, gen, seed);
                u32 how;
                bool hw = diagonal ? TRI_GE_TEST >= 31 : TRI_GE_TEST >= 15;
                if (gfx2_check_actual(a, gen, &op, &how) ||
                    how != (hw ? GFX2_HOW_HW : GFX2_HOW_SW)) pc98_host_exit(43);
                struct gfx2_rect changed;
                if (gfx2_sw_select(&ref)(&ref, &changed)) pc98_host_exit(42);
                u32 before = ge_fills;
                issue(a, gen, op);
                bool issued = hw && (diagonal || len);
                if (ge_fills != before + issued || (issued && !diagonal && ge_solid != 0x4000))
                    pc98_host_exit(43);
                issue(a, gen, read);
                if (memcmp(got, expected, sizeof(got))) pc98_host_exit(54);
                /* A write beyond the marked span is invisible to RAM readback. */
                if (issued) {
                    const struct tri_surface *v = &diag->context->draw->v;
                    for (int y = 0; y < 32; ++y)
                        if (memcmp(trident_aperture + v->off + y*v->pitch, expected[y], 32))
                            pc98_host_exit(54);
                }
            }
        }
    }
}

static void check_layout(u32 a, u32 gen)
{
    struct trident_device *d = diag->context;
    GFX2_Op op = {.op=GFX2_OP_FILL, .dw=1, .dh=1, .rop=GFX2_ROP_PATCOPY};
    u32 how;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &op.dst) ||
        gfx2_check_actual(a, gen, &op, &how) || how != GFX2_HOW_HW || !d->draw)
        pc98_host_exit(56);
    bounded(d);
    u32 pitch = resources.display.pitch, bytes = pitch * resources.display.height;
    unsigned kinds = 0;
    for (struct tri_vram_block *b = d->vram.blocks; b; b = b->next) {
        if (b->off < bytes) pc98_host_exit(56);
        for (struct tri_vram_block *p = b->next; p; p = p->next)
            if (b->off < p->off+p->bytes && p->off < b->off+b->bytes) pc98_host_exit(56);
        kinds |= 1u << b->kind;
        if (b->kind == TRI_VRAM_PATTERN && (b->off != bytes || b->bytes != 64))
            pc98_host_exit(56);
        if (b->kind == TRI_VRAM_CURSOR && (b->off != bytes + pitch || b->bytes != 16384))
            pc98_host_exit(56);
        if (b->kind == TRI_VRAM_2D &&
            (b->off % (pitch*8) || b->bytes != bytes ||
             (resources.display.height == 480 &&
              b->off + bytes != (pitch == 2048 ? 1998848u : 1007616u))))
            pc98_host_exit(56);
    }
    if (kinds != ((1u << TRI_VRAM_2D) | (1u << TRI_VRAM_PATTERN) | (1u << TRI_VRAM_CURSOR)))
        pc98_host_exit(56);
}

static void video_case(u32 a, u32 gen, u32 draw, u32 w, u32 h, u32 faces)
{
    static u32 image[720*480/2];
    struct trident_device *d = diag->context;
    struct gfx2_surf frame = {.kva=(u8 *)image, .pitch=2*w};
    struct layer_candidate c = {.w=w, .h=h, .frame={&frame},
        .params={.fmt=GFX2_VIDEO_FMT_YUY2, .filter=GFX2_VIDEO_FILTER_NEAREST,
                 .src={0,0,352,h}, .target={0,0,640,480}}}; /* The line is 384 at most. */
    struct layer_res res = {0};
    GFX2_Op fill = {.op=GFX2_OP_FILL, .dst=draw, .dw=640, .dh=480,
                    .fg.v=0x1234, .rop=GFX2_ROP_PATCOPY};
    u32 how, value;
    issue(a, gen, fill);
    FAIL_IF(!d->draw || tri_layer_check(d, &c, &how) || how != GFX2_HOW_HW || d->draw, "GE video");
    GFX2_Op read = {.op=GFX2_OP_READBACK, .src=draw, .sw=2, .sh=1, .sy=479,
                    .data=(u32)&value, .pitch=4};
    issue(a, gen, read);
    FAIL_IF(value != 0x12341234, "GE video");
    /* Drawing between the check and prepare takes V back. */
    fill.fg.v = 0x5678;
    issue(a, gen, fill);
    FAIL_IF(!d->draw || tri_layer_prepare(d, &c, &res) || d->draw ||
            d->video.faces != faces || d->video.allocation.bytes != faces*w*h*2, "GE video");
    issue(a, gen, read);
    FAIL_IF(value != 0x56785678 || gfx2_check_actual(a, gen, &fill, &how) ||
            how != GFX2_HOW_SW, "GE video");
    for (u32 i = 0; i < 2; ++i) {
        image[0] = 0x80108010 + i;
        FAIL_IF(tri_layer_display(d, &c, &res) || d->video.face != (faces == 2 && !i) ||
                memcmp(trident_aperture + d->video.allocation.off + d->video.face*w*h*2,
                       image, w*h*2), "GE video");
    }
    FAIL_IF(tri_video_stop(d, true) || gfx2_check_actual(a, gen, &fill, &how) ||
            how != GFX2_HOW_HW || !d->draw, "GE video");
}

static void test_ge(u32 a, u32 gen, u32 display)
{
    struct trident_device *d = diag->context;
    struct trident_io io = *d->io;
    io.write8 = ge_fake_write;
    io.read32 = ge_fake_read;
    d->io = &io;
    chip.pc98_initialized = true;
    u32 draw;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(40);
    if (d->settings.ge != TRI_GE_TEST || resources.display.pitch != (TRI_GE_TEST ? 1024 : 640) ||
        d->accel.initialized != !!TRI_GE_TEST || d->draw) pc98_host_exit(40);
    bounded(d);
    if (TRI_GE_TEST >= 63) check_layout(a, gen);
    fill_cases(a, gen, draw, display);
    line_cases(a, gen, draw);
    pattern_cases(a, gen, draw);
    key_cases(a, gen, draw);
    if (TRI_GE_TEST == 31) diagnostic(a, gen, draw);
    /* Leave V newer than RAM for the mode changes below. */
    issue(a, gen, (GFX2_Op){.op=GFX2_OP_FILL, .dst=draw, .dw=27, .dh=4,
                             .rop=GFX2_ROP_PATCOPY, .fg.v=85});
    static const u8 formats[] = {GFX2_FMT_RGB565, GFX2_FMT_XRGB8888, GFX2_FMT_INDEX8};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            GFX2_ModeInfo m;
            if (gfx2_mode_get(a, 0, formats[i], j, &m) ||
                gfx2_mode_set(a, 0, 1, m.id, display) ||
                gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
                gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(49);
            bool ge = (TRI_GE_TEST && formats[i] == GFX2_FMT_INDEX8) ||
                      (TRI_GE_TEST >= 63 && formats[i] == GFX2_FMT_RGB565);
            if (d->mode.selected.id != m.id || d->draw || d->accel.initialized != ge ||
                resources.display.pitch != ((ge ? 1024u : m.w) * resources.display.cpp) ||
                display_capacity != 1228800)
                pc98_host_exit(40);
            bounded(d);
            for (struct tri_vram_block *p = d->vram.blocks; p; p = p->next)
                if (p->kind == TRI_VRAM_2D) pc98_host_exit(49);
            if (TRI_GE_TEST >= 63 && ge) {
                check_layout(a, gen);
                if (i == 0 && !j) {
                    cpp = 2;
                    pattern_cases(a, gen, draw);
                    video_case(a, gen, draw, 352, 240, 2);
                    video_case(a, gen, draw, 720, 480, 1);
                    key_cases(a, gen, draw);
                    if (TRI_GE_TEST == 63) diagnostic(a, gen, draw);
                    cpp = 1;
                    visit_child(a, gen);
                    check_layout(a, gen);
                    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display)) pc98_host_exit(49);
                }
            }
        }
    }
    if (TRI_GE_TEST >= 3) {
        GFX2_Op op = {.op=GFX2_OP_FILL, .dst=draw, .dw=8, .dh=1,
                      .rop=GFX2_ROP_PATCOPY, .fg.v=13};
        issue(a, gen, op);
        if (!d->draw) pc98_host_exit(49);
        d->settings.ge = TRI_GE_BASE;
        u32 how;
        if (gfx2_check_actual(a, gen, &op, &how) || how != GFX2_HOW_SW || !d->draw)
            pc98_host_exit(43);
        u32 reads = ge_reads;
        gfx2_binding_release(gfx2_active(), &gfx2_active()->head[0].binding);
        if (d->draw || ge_reads != reads) pc98_host_exit(49);
        for (struct tri_vram_block *p = d->vram.blocks; p; p = p->next)
            if (p->kind == TRI_VRAM_2D) pc98_host_exit(49);
    }
    pc98_host_exit(0);
}
