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
        api->kprintf(7, op.flags & GFX2_F_SRCKEY ? "gfx2_ge key SKIP how=%u\n" :
                     "gfx2_ge SKIP how=%u\n", how);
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
    api->kprintf(7, "gfx2_ge line case=%d major=%d minor=%d oct=%d diff=%d%s%s\n",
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
    int hv = !strcmp(fn, "hv");
    int line = !strcmp(fn, "line");
    int bad = 0, ran = 0;
    int key = !strcmp(fn, "key");
    int cases = key ? 3 : hv ? 32 : line ? 20 : 16;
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
            } else if (hv) {
                int vertical = c & 2, reverse = c & 1;
                int edge = (vertical ? h : w) - 1;
                int lengths[] = {1, 2, 29, edge};
                int len = c < 16 ? lengths[c / 4] : 29;
                int lo = len == edge ? 0 : 13;
                int start = reverse ? lo + len : lo, end = reverse ? lo : lo + len;
                op = (GFX2_Op){.op=GFX2_OP_LINE, .dst=draw,
                    .dx=vertical ? n : start, .dy=vertical ? start : n,
                    .sx=vertical ? n : end, .sy=vertical ? end : n,
                    .rop=c < 16 ? GFX2_ROP_PATCOPY : rops[c-16],
                    .fg.v=n ? (0x53+n*27)*scale : white,
                    .flags=GFX2_F_CLIP, .cx=vertical ? n : lo, .cy=vertical ? lo : n,
                    .cw=vertical ? 1 : len+1, .ch=vertical ? len+1 : 1};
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
            } else if (!strcmp(fn, "copy")) {
                /* Each direction touches the outermost row or column. */
                int x = n % 4 < 2, y = !x;
                op = (GFX2_Op){.op=GFX2_OP_COPY, .src=draw, .dst=draw,
                    .sx=n&1 ? 0 : x, .sy=n&1 ? 0 : y,
                    .dx=n&1 ? x : 0, .dy=n&1 ? y : 0,
                    .sw=w-x, .dw=w-x, .sh=h-y, .dh=h-y, .rop=c*0x11};
                if (n >= 4) {
                    op.flags = GFX2_F_CLIP;
                    op.cx = 23; op.cy = 13; op.cw = w-41; op.ch = h-31;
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
                api->kprintf(7, "gfx2_ge pixel fn=%s case=%d x=%d y=%d want=%u got=%u\n",
                             fn, c*8+n, i%w, i/w, pixel(&want, i), pixel(&got, i));
                return FAIL;
            }
        }
    }
    if (line) api->kprintf(7, "gfx2_ge line cases=%d bad=%d\n", ran, bad);
    return bad ? FAIL : PASS;
}

static int run(KernelAPI *api, u32 a, const char *fn)
{
    u32 gen, draw, ref;
    GFX2_SurfaceDesc d;
    if (api->gfx2_adapter_gen(a, &gen) ||
        api->gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) ||
        api->gfx2_surface_desc(draw, &d)) return FAIL;
    if (d.fmt != (cpp == 2 ? GFX2_FMT_RGB565 : GFX2_FMT_INDEX8) || d.w != WIDTH || d.h > HEIGHT) return SKIP;
    if (api->gfx2_surface_create(a, d.w, d.h, d.fmt, GFX2_POOL_SYSMEM,
                                 GFX2_USE_RENDER2D, &ref)) return FAIL;
    int rc = PASS;
    static const char *const names[] = {"fill", "copy", "hv", "line", "key"};
    int all = !strcmp(fn, "all");
    for (int i = 0; !rc && i < 5; ++i) {
        if (!all && strcmp(fn, names[i])) continue;
        rc = exercise(api, a, gen, draw, ref, d.w, d.h, names[i]);
        if (all && rc == SKIP && !strcmp(names[i], "key")) rc = PASS;
    }
    return api->gfx2_surface_free(ref) ? FAIL : rc;
}

static int run_565(KernelAPI *api, u32 a, const char *fn)
{
    GFX2_HeadInfo head;
    GFX2_ModeInfo mode;
    int count = api->gfx2_mode_count(a, 0, GFX2_FMT_RGB565);
    if (count < 0 || api->gfx2_head_info(a, 0, &head)) return FAIL;
    u32 home = head.mode_id;
    for (int i = 0; i < count; ++i) {
        if (api->gfx2_mode_get(a, 0, GFX2_FMT_RGB565, i, &mode)) return FAIL;
        if (mode.w != WIDTH || mode.h != HEIGHT) continue;
        if (api->gfx2_mode_set(a, 0, head.connector_mask, mode.id, head.scanout_sid)) return FAIL;
        cpp = 2;
        int rc = run(api, a, fn);
        if (api->gfx2_head_info(a, 0, &head) ||
            api->gfx2_mode_set(a, 0, head.connector_mask, home, head.scanout_sid)) return FAIL;
        return rc;
    }
    return SKIP;
}

int main(int argc, char **argv, KernelAPI *api)
{
    int rc = FAIL;
    GX *g;
    if ((argc != 2 && (argc != 3 || strcmp(argv[2], "565"))) ||
        (strcmp(argv[1], "fill") && strcmp(argv[1], "copy") &&
         strcmp(argv[1], "hv") && strcmp(argv[1], "line") && strcmp(argv[1], "key") && strcmp(argv[1], "all"))) {
        api->kprintf(7, "Usage: gfx2_ge fill|copy|hv|line|key|all [565]\n");
        return FAIL;
    }
    if (!gfx2_draw_enter(0, &g)) {
        int count = api->gfx2_adapter_count();
        for (int i = 0; i < count; ++i) {
            GFX2_AdapterInfo info;
            if (api->gfx2_adapter_info(i, &info)) break;
            if (!(info.flags & GFX2_AF_ACTIVE)) continue;
            if (info.backend_kind != OS32_SURFACE_TRIDENT) rc = SKIP;
            else rc = argc == 3 ? run_565(api, i, argv[1]) : run(api, i, argv[1]);
            break;
        }
        if (gfx2_draw_close(g)) rc = FAIL;
    }
    api->kprintf(7, "gfx2_ge %s\n", rc == PASS ? "PASS" : rc == SKIP ? "SKIP" : "FAIL");
    return rc;
}
