#include "userland/lib/gfx/v2/mpeg_int.h"

static GFX2_MpegMacroblock intra(u32 fmt, u32 w, u32 h)
{
    GFX2_MpegMacroblock c = {.h={6,1108}, .dst={.fmt=fmt,.w=w,.h=h}, .stage=1, .cbp=63};
    c.dst.p[0].sid = 1;
    if (fmt >= 3) c.dst.p[1].sid = 2;
    if (fmt == 3 || fmt == 4) c.dst.p[2].sid = 3;
    return c;
}

static void reference(GFX2_MpegMacroblock *c, u32 need)
{
    c->src[0] = c->dst;
    for (int i = 0; i < 3; ++i)
        if (c->src[0].p[i].sid) c->src[0].p[i].sid += 3;
    for (int k = 0; k < 2; ++k) c->tap[k][0].ref = (need >> k) & 1;
}

static int validate(const GFX2_MpegMacroblock *c)
{
    int rc = mpeg_picture(c);
    return rc ? rc : mpeg_shape(c, c);
}

#define BAD(field, value) do { GFX2_MpegMacroblock b = c; b.field = (value); \
    if (validate(&b) != OS32_ERR_INVAL) return 1; } while (0)

static int fields(void)
{
    GFX2_MpegMacroblock c = intra(3,16,16);
    if (validate(&c)) return 1;
    BAD(h.code,5); BAD(h.bytes,411);
    BAD(dst.fmt,0); BAD(dst.fmt,6); BAD(dst.w,0); BAD(dst.h,0);
    BAD(dst.w,65536); BAD(dst.h,65536);
    BAD(dst.p[2].sid,0); BAD(dst.p[1].sid,1);
    BAD(picture,3); BAD(picture,1);
    BAD(dct,2); BAD(pred,5); BAD(stage,3);
    BAD(mbx,1); BAD(mby,1); BAD(mbx,~0u);
    c = intra(5,65520,65520);
    c.mbx = c.mby = 4094;
    if (validate(&c)) return 1;
    BAD(dst.p[2].gen,1); BAD(dst.p[2].sid,3);
    c = intra(3,16,32);
    c.picture = c.dct = 1;
    c.pred = 2;
    reference(&c,1);
    if (validate(&c)) return 1;
    BAD(pred,1);
    c = intra(3,16,16);
    c.pred = GFX2_MPEG_PRED_FRAME;
    reference(&c,1);
    if (validate(&c)) return 1;
    BAD(pred,GFX2_MPEG_PRED_SPLIT16X8);
    return 0;
}

static int coefficients(void)
{
    GFX2_MpegMacroblock c = intra(3,16,16);
    c.stage = 0;
    static const u32 scales[] = {1,3,5,7,10,62,64,72,80,88,96,104,112};
    for (unsigned i = 0; i < sizeof(scales)/sizeof(*scales); ++i) {
        c.scale = scales[i];
        if (validate(&c)) return 1;
    }
    BAD(scale,0); BAD(scale,9); BAD(scale,66); BAD(scale,120);
    return 0;
}

static int partitions(void)
{
    GFX2_MpegMacroblock c = intra(3,16,32);
    static const u32 parts[][5] = {{0,1,2,2,2}, {0,1,1,2,1}};
    for (c.picture = 0; c.picture < 2; ++c.picture)
        for (c.pred = 0; c.pred < 5; ++c.pred)
            if (mpeg_parts(&c) != parts[c.picture][c.pred]) return 1;
    return 0;
}

static int taps(void)
{
    GFX2_MpegMacroblock c = intra(3,16,16);
    c.pred = 2;
    reference(&c,3);
    if (validate(&c)) return 1;
    BAD(src[0].fmt,4); BAD(src[0].w,1); BAD(src[0].h,1);
    BAD(src[0].p[1].sid,4); BAD(src[0].p[2].sid,0);
    c = intra(4,16,16);
    c.pred = 1;
    reference(&c,1);
    c.tap[0][0].dx = -32768;
    c.tap[0][0].dy = 32767;
    c.tap[0][1].ref = 2;
    c.src[1] = c.src[0];
    if (validate(&c)) return 1;
    BAD(tap[0][1].ref,3); BAD(tap[0][0].parity,1);
    c.tap[0][0] = c.tap[0][1];
    c.src[0] = (GFX2_VideoFrame){0};
    if (validate(&c)) return 1;
    BAD(tap[0][0].ref,0);
    c.pred = 4;
    c.tap[0][1].parity = 1;
    c.tap[1][0] = c.tap[0][1];
    c.tap[1][1] = c.tap[0][0];
    if (validate(&c)) return 1;
    BAD(tap[1][1].ref,0); BAD(tap[1][0].parity,0); BAD(tap[0][1].parity,0);
    return 0;
}

static int overlap(void)
{
    GFX2_MpegMacroblock c = intra(3,16,32);
    c.dct = c.picture = 1;
    c.pred = 2;
    c.src[0] = c.dst;
    c.tap[0][0] = (GFX2_MpegTap){.ref=1,.parity=1};
    if (validate(&c)) return 1;
    BAD(tap[0][0].parity,0); BAD(tap[0][0].parity,2);
    BAD(picture,0); BAD(src[0].p[2].gen,1); BAD(src[0].p[2].sid,9);
    BAD(tap[0][1].ref,1);
    c.pred = 4;
    c.tap[0][1] = c.tap[0][0];
    c.tap[0][0] = (GFX2_MpegTap){.ref=2};
    c.src[1] = c.dst;
    for (int i = 0; i < 3; ++i) c.src[1].p[i].sid += 3;
    if (validate(&c)) return 1;
    BAD(src[1],c.dst); BAD(src[1].p[2].sid,1);
    return 0;
}

void _start(void)
{
    int rc = fields() ? 1 : coefficients() ? 2 : partitions() ? 3 :
             taps() ? 4 : overlap() ? 5 : 0;
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
}
