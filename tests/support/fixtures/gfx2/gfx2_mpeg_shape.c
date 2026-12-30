#include "userland/lib/gfx/v2/mpeg_int.h"

struct input {
    GFX2_MpegHead head;
    GFX2_MpegItem item;
};

static struct input intra(u32 fmt, u32 w, u32 h)
{
    struct input c = {.head.dst={.fmt=fmt,.w=w,.h=h},
                      .item={.scale=1, .cbp=63, .n={1,1,1,1,1,1}}};
    c.head.dst.p[0].sid = 1;
    if (fmt >= 3) c.head.dst.p[1].sid = 2;
    if (fmt == 3 || fmt == 4) c.head.dst.p[2].sid = 3;
    return c;
}

static void reference(struct input *c, u32 need)
{
    c->head.src[0] = c->head.dst;
    for (int i = 0; i < 3; ++i)
        if (c->head.src[0].p[i].sid) c->head.src[0].p[i].sid += 3;
    for (int k = 0; k < 2; ++k) c->item.tap[k][0].ref = (need >> k) & 1;
}

static int validate(const struct input *c)
{
    int rc = mpeg_picture(&c->head);
    return rc ? rc : mpeg_shape(&c->head, &c->item);
}

#define BAD(field, value) do { struct input b = c; b.field = (value); \
    if (validate(&b) != OS32_ERR_INVAL) return 1; } while (0)

static int fields(void)
{
    struct input c = intra(3,16,16);
    if (validate(&c)) return 1;
    BAD(item.n[0],0); BAD(item.n[5],65); BAD(item.n[6],1); BAD(item.n[7],1);
    BAD(head.dst.fmt,0); BAD(head.dst.fmt,6); BAD(head.dst.w,0); BAD(head.dst.h,0);
    BAD(head.dst.w,65536); BAD(head.dst.h,65536);
    BAD(head.dst.p[2].sid,0); BAD(head.dst.p[1].sid,1);
    BAD(head.picture,3); BAD(head.picture,1);
    BAD(item.dct,2); BAD(item.pred,5); BAD(head.dc_precision,4);
    BAD(item.mbx,1); BAD(item.mby,1); BAD(item.mbx,~0u);
    c = intra(5,65520,65520);
    c.item.mbx = c.item.mby = 4094;
    if (validate(&c)) return 1;
    BAD(head.dst.p[2].gen,1); BAD(head.dst.p[2].sid,3);
    c = intra(3,16,32);
    c.head.picture = c.item.dct = 1;
    c.item.pred = 2;
    reference(&c,1);
    if (validate(&c)) return 1;
    BAD(item.pred,1);
    c = intra(3,16,16);
    c.item.pred = GFX2_MPEG_PRED_FRAME;
    reference(&c,1);
    if (validate(&c)) return 1;
    BAD(item.pred,GFX2_MPEG_PRED_SPLIT16X8);
    return 0;
}

static int coefficients(void)
{
    struct input c = intra(3,16,16);
    static const u32 scales[] = {1,3,5,7,10,62,64,72,80,88,96,104,112};
    for (unsigned i = 0; i < sizeof(scales)/sizeof(*scales); ++i) {
        c.item.scale = scales[i];
        if (validate(&c)) return 1;
    }
    BAD(item.scale,0); BAD(item.scale,9); BAD(item.scale,66); BAD(item.scale,120);
    return 0;
}

static int partitions(void)
{
    struct input c = intra(3,16,32);
    static const u32 parts[][5] = {{0,1,2,2,2}, {0,1,1,2,1}};
    for (c.head.picture = 0; c.head.picture < 2; ++c.head.picture)
        for (c.item.pred = 0; c.item.pred < 5; ++c.item.pred)
            if (mpeg_parts(&c.head, &c.item) != parts[c.head.picture][c.item.pred]) return 1;
    return 0;
}

static int taps(void)
{
    struct input c = intra(3,16,16);
    c.item.pred = 2;
    reference(&c,3);
    if (validate(&c)) return 1;
    BAD(head.src[0].fmt,4); BAD(head.src[0].w,1); BAD(head.src[0].h,1);
    BAD(head.src[0].p[1].sid,4); BAD(head.src[0].p[2].sid,0);
    c = intra(4,16,16);
    c.item.pred = 1;
    reference(&c,1);
    c.item.tap[0][0].dx = -32768;
    c.item.tap[0][0].dy = 32767;
    c.item.tap[0][1].ref = 2;
    c.head.src[1] = c.head.src[0];
    if (validate(&c)) return 1;
    BAD(item.tap[0][1].ref,3); BAD(item.tap[0][0].parity,1);
    c.item.tap[0][0] = c.item.tap[0][1];
    c.head.src[0] = (GFX2_VideoFrame){0};
    if (validate(&c)) return 1;
    BAD(item.tap[0][0].ref,0);
    c.item.pred = 4;
    c.item.tap[0][1].parity = 1;
    c.item.tap[1][0] = c.item.tap[0][1];
    c.item.tap[1][1] = c.item.tap[0][0];
    if (validate(&c)) return 1;
    BAD(item.tap[1][1].ref,0); BAD(item.tap[1][0].parity,0); BAD(item.tap[0][1].parity,0);
    return 0;
}

static int overlap(void)
{
    struct input c = intra(3,16,32);
    c.item.dct = c.head.picture = 1;
    c.item.pred = 2;
    c.head.src[0] = c.head.dst;
    c.item.tap[0][0] = (GFX2_MpegTap){.ref=1,.parity=1};
    if (validate(&c)) return 1;
    BAD(item.tap[0][0].parity,0); BAD(item.tap[0][0].parity,2);
    BAD(head.picture,0); BAD(head.src[0].p[2].gen,1); BAD(head.src[0].p[2].sid,9);
    BAD(item.tap[0][1].ref,1);
    c.item.pred = 4;
    c.item.tap[0][1] = c.item.tap[0][0];
    c.item.tap[0][0] = (GFX2_MpegTap){.ref=2};
    c.head.src[1] = c.head.dst;
    for (int i = 0; i < 3; ++i) c.head.src[1].p[i].sid += 3;
    if (validate(&c)) return 1;
    BAD(head.src[1],c.head.dst); BAD(head.src[1].p[2].sid,1);
    return 0;
}

void _start(void)
{
    int rc = fields() ? 1 : coefficients() ? 2 : partitions() ? 3 :
             taps() ? 4 : overlap() ? 5 : 0;
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
}
