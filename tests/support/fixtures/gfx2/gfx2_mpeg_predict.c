#include "../fail.h"
#include "userland/lib/gfx/v2/mpeg_int.h"

struct source {
    u8 *base;
    u32 pitch, w, h, step, byte;
};
struct mpeg_tap {
    struct source src;
    u32 parity;
    int dx, dy;
};
struct mpeg_plan {
    const GFX2_MpegHead *head;
    const GFX2_MpegItem *item;
    u32 rows;
    struct { u32 count; struct mpeg_tap tap[2]; } part[2];
};

void mpeg_residual(const GFX2_MpegHead *head, const GFX2_MpegItem *c, u32 b, const u32 *level, short out[64])
{
    (void)head; (void)c; (void)b; (void)level;
    for (int i = 0; i < 64; ++i) out[i] = 0;
}

static u8 sample(const struct mpeg_plan *p, u32 x, u32 y)
{
    static u8 dst[3][64][32], blank[64][32];
    GFX2_MpegHead head = *p->head;
    GFX2_MpegItem c = *p->item;
    const struct source *src = &p->part[0].tap[0].src;
    int uv = src->step == 2, comp = uv || p->rows == 8;
    int scale = comp ? 2 : 1;
    head.dst.fmt = uv ? GFX2_VIDEO_FMT_NV12 : GFX2_VIDEO_FMT_I420;
    c.mbx = x / (comp ? 8 : 16);
    struct mpeg_view views[3][3];
    for (int g = 0; g < 3; g++) {
        views[0][g] = (struct mpeg_view){dst[g][0],32,32,64,g && uv ? 2 : 1};
        views[1][g] = views[2][g] = (struct mpeg_view){blank[0],32,32,64,1};
    }
    for (u32 k = 0; k < mpeg_parts(&head, &c); k++)
        for (u32 j = 0; j < p->part[k].count; j++) {
            const struct mpeg_tap *t = &p->part[k].tap[j];
            const struct source *v = &t->src;
            views[j+1][comp] = (struct mpeg_view){v->base,v->pitch,v->w,v->h,v->step};
            c.tap[k][j] = (GFX2_MpegTap){j+1,t->parity,t->dx*scale,t->dy*scale};
        }
    mpeg_cpu(&head, &c, 1, NULL, views);
    return dst[comp][y][x * src->step + src->byte];
}

static int halves(void)
{
    u8 a[] = {0,0,99, 0,1,99}, q[] = {2,2,2,2};
    GFX2_MpegHead head = {0};
    GFX2_MpegItem cmd = {.pred=GFX2_MPEG_PRED_FRAME};
    struct mpeg_plan p = {.head=&head, .item=&cmd, .part={{1, {
        {{a,3,2,2,1,0},0,1,1}, {{q,2,2,2,1,0},0,0,0}
    }}}};
    if (sample(&p,0,0) != 0) FAIL("half sample");
    p.part[0].count = 2;
    if (sample(&p,0,0) != 1) FAIL("half sample (two taps)");
    a[4] = 2;
    if (sample(&p,0,0) != 2) FAIL("average");

    p.part[0].count = 1;
    struct mpeg_tap *t = &p.part[0].tap[0];
    a[0] = 5;
    a[1] = 12;
    a[3] = 20;
    t->dy = 0;
    if (sample(&p,0,0) != 9) FAIL("half sample (horizontal)");
    t->dx = 0;
    t->dy = 1;
    if (sample(&p,0,0) != 13) FAIL("half sample (vertical)");
    t->dx = t->dy = -1;
    if (sample(&p,0,0) != 5) FAIL("edge");
    t->dx = t->dy = 1;
    if (sample(&p,1,1) != 2) FAIL("edge (corner)");
    return 0;
}

static int fields(void)
{
    u8 a[] = {10,20,31,42,53};
    struct source v = {a,1,1,5,1,0};
    GFX2_MpegHead head = {0};
    GFX2_MpegItem cmd = {.pred=GFX2_MPEG_PRED_FIELD};
    struct mpeg_plan p = {.head=&head, .item=&cmd, .rows=16, .part={
        {1,{{v,1,0,1}}}, {1,{{v,0,0,2}}}
    }};
    for (cmd.dct = 0; cmd.dct <= 1; ++cmd.dct)
        if (sample(&p,0,0) != 31 || sample(&p,0,1) != 31 ||
            sample(&p,0,2) != 42 || sample(&p,0,3) != 53 ||
            sample(&p,0,4) != 42) FAIL("field");
    head.picture = GFX2_MPEG_PICTURE_BOTTOM;
    cmd.dct = GFX2_MPEG_DCT_FIELD;
    if (sample(&p,0,3) != 42) FAIL("field (odd)");
    return 0;
}

static int split(void)
{
    static u8 a[64][18], q[64][18];
    for (int r = 0; r < 64; ++r)
        for (int x = 0; x < 16; ++x) {
            a[r][x] = 3*r + x;
            q[r][x] = 40 + 3*r + x;
        }
    struct source v = {&a[0][0],18,16,64,1,0}, w = {&q[0][0],18,16,64,1,0};
    GFX2_MpegHead head = {0};
    GFX2_MpegItem cmd = {.pred=GFX2_MPEG_PRED_SPLIT16X8, .dct=GFX2_MPEG_DCT_FIELD, .mby=1};
    struct mpeg_plan p = {.head=&head, .item=&cmd, .part={
        {2,{{v,1,0,0},{w,0,2,2}}}, {2,{{v,0,4,-2},{w,1,6,0}}}
    }};
    for (head.picture = 1; head.picture <= 2; ++head.picture) {
        for (p.rows = 8; p.rows <= 16; p.rows *= 2) {
            u32 b = p.rows + p.rows/2;
            u32 y = 2*b + head.picture-1;
            /* At x=2 the two pairs contribute (5,49) and (-2,48) plus 6b. */
            if (sample(&p,2,y-2) != 6*(b-1)+27 ||
                sample(&p,2,y) != 6*b+23) FAIL("split");
        }
    }
    return 0;
}

static int dual(void)
{
    u8 a[] = {10,12,20,22}, q[] = {30,34,50,54};
    struct source v = {a,2,2,2,1,0}, w = {q,2,2,2,1,0};
    GFX2_MpegHead head = {0};
    GFX2_MpegItem cmd = {.pred=GFX2_MPEG_PRED_DUAL_PRIME};
    struct mpeg_plan p = {.head=&head, .item=&cmd, .rows=16, .part={
        {2,{{v,0,0,0},{w,1,2,0}}}, {2,{{v,1,2,0},{w,0,0,0}}}
    }};
    if (sample(&p,0,0) != 32 || sample(&p,0,1) != 26) FAIL("dual prime");
    cmd.dct = GFX2_MPEG_DCT_FIELD;
    head.picture = GFX2_MPEG_PICTURE_TOP;
    a[0] = 14;
    if (sample(&p,0,0) != 34) FAIL("dual prime (first)");
    head.picture = GFX2_MPEG_PICTURE_BOTTOM;
    p.part[0] = p.part[1];
    q[0] = 40;
    if (sample(&p,0,1) != 31) FAIL("dual prime (second)");
    return 0;
}

static int views(void)
{
    u8 uv[] = {1,2,3,4,99, 5,6,7,8,99};
    u8 wide[32] = {[16]=19, [17]=83};
    GFX2_MpegHead head = {0};
    GFX2_MpegItem cmd = {.pred=GFX2_MPEG_PRED_FRAME};
    struct mpeg_plan p = {.head=&head, .item=&cmd, .part={{1, {{{uv,5,2,2,2,0},0,0,0}}}}};
    struct mpeg_tap *t = &p.part[0].tap[0];
    if (sample(&p,1,1) != 7) FAIL("NV12");
    t->src.byte = 1;
    if (sample(&p,1,1) != 8) FAIL("NV12 (V component)");
    t->src = (struct source){wide,32,32,1,1,0};
    if (sample(&p,16,0) != 19) FAIL("coded width");
    t->dx = 2;
    if (sample(&p,16,0) != 83) FAIL("coded width (shifted)");
    return 0;
}

void _start(void)
{
    int rc = halves() ?: fields() ?: split() ?: dual() ?: views();
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
}
