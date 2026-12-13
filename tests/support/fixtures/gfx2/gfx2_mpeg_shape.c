#include "userland/lib/gfx/v2/mpeg_int.h"

static Block intra(u32 fmt, u32 w, u32 h)
{
    Block c = {.h={6,412}, .dst={.fmt=fmt,.w=w,.h=h}, .stage=1, .coeff={9}};
    c.dst.p[0].sid = 1;
    if (fmt >= 3) c.dst.p[1].sid = 2;
    if (fmt == 3 || fmt == 4) c.dst.p[2].sid = 3;
    return c;
}

static void reference(Block *c, u32 need)
{
    c->src[0] = c->dst;
    for (int i = 0; i < 3; ++i)
        if (c->src[0].p[i].sid) c->src[0].p[i].sid += 3;
    for (int k = 0; k < 2; ++k) c->tap[k][0].ref = (need >> k) & 1;
}

#define BAD(field, value) do { Block b = c; b.field = (value); \
    if (mpeg_shape(&b, &s) != OS32_ERR_INVAL) return 1; } while (0)

static int fields(void)
{
    struct mpeg_shape s;
    Block c = intra(3,16,16);
    if (mpeg_shape(&c,&s) || s.need || s.count != 64 || s.use_src) return 1;
    BAD(h.code,5); BAD(h.bytes,411); BAD(check,2);
    BAD(dst.fmt,0); BAD(dst.fmt,6); BAD(dst.w,0); BAD(dst.h,0);
    BAD(dst.w,65536); BAD(dst.h,65536);
    BAD(dst.p[2].sid,0); BAD(dst.p[1].sid,1);
    BAD(component,3); BAD(block,4); BAD(picture,3); BAD(picture,1);
    BAD(dct,2); BAD(pred,5); BAD(stage,3);
    BAD(mbx,1); BAD(mby,1); BAD(mbx,~0u);
    c.component = 2;
    BAD(block,1);
    c = intra(5,65535,65535);
    c.mbx = c.mby = 4095;
    if (mpeg_shape(&c,&s)) return 1;
    BAD(dst.p[2].gen,1); BAD(dst.p[2].sid,3);
    c = intra(1,17,33);
    c.picture = c.dct = c.mby = c.mbx = 1;
    if (mpeg_shape(&c,&s) || s.count != 1) return 1;
    BAD(picture,2); BAD(dst.p[1].sid,2);
    c.pred = 2;
    reference(&c,1);
    if (mpeg_shape(&c,&s)) return 1;
    BAD(pred,1);
    c = intra(3,16,8);
    c.pred = GFX2_MPEG_PRED_FRAME;
    reference(&c,1);
    if (mpeg_shape(&c,&s) || s.need != 1) return 1;
    BAD(pred,GFX2_MPEG_PRED_SPLIT16X8);
    return 0;
}

static int coefficients(void)
{
    struct mpeg_shape s;
    Block c = intra(3,16,16);
    BAD(coeff[0],8); BAD(coeff[0],2049); BAD(coeff[0],-2049);
    BAD(matrix[63],1); BAD(scale,1);
    c.coeff[0] = -2048;
    c.coeff[63] = 2047;
    if (mpeg_shape(&c,&s)) return 1;
    c.stage = 0;
    c.coeff[0] = 0;
    c.coeff[1] = -2047;
    for (int i = 0; i < 64; ++i) c.matrix[i] = 255;
    static const u32 scales[] = {1,3,5,7,10,62,64,72,80,88,96,104,112};
    for (unsigned i = 0; i < sizeof(scales)/sizeof(*scales); ++i) {
        c.scale = scales[i];
        if (mpeg_shape(&c,&s)) return 1;
    }
    BAD(scale,0); BAD(scale,9); BAD(scale,66); BAD(scale,120);
    BAD(matrix[63],0); BAD(coeff[0],-1); BAD(coeff[1],-2048); BAD(coeff[2],2048);
    c = intra(3,1,1);
    c.block = 3;
    c.stage = 2;
    c.coeff[0] = 0;
    c.pred = 1;
    if (mpeg_shape(&c,&s) || s.count || s.need || s.use_src) return 1;
    BAD(pred,0); BAD(coeff[63],1); BAD(scale,2); BAD(matrix[0],1);
    BAD(tap[1][0].dx,1); BAD(src[1].p[2].gen,1);
    return 0;
}

static int partitions(void)
{
    struct mpeg_shape s;
    for (u32 b = 0; b < 4; ++b) {
        for (int mode = 0; mode < 3; ++mode) {
            Block c = intra(3,16,32);
            c.block = b;
            c.picture = mode == 2;
            c.dct = mode != 0;
            c.pred = mode == 2 ? 3 : 2;
            u32 need = !mode ? 3 : b < 2 ? 1 : 2;
            reference(&c,need);
            if (mpeg_shape(&c,&s) || s.need != need || s.count != 64 ||
                s.nw != 16 || s.nh != 16 || s.use_src != 1) return 1;
            if (need == 1) BAD(tap[1][0].ref,1);
        }
    }
    for (u32 fmt = 1; fmt <= 5; ++fmt) {
        Block c = intra(fmt,15,31);
        c.component = c.picture = c.dct = 1;
        c.pred = 3;
        u32 need = fmt <= 2 ? 1 : 3;
        reference(&c,need);
        if (mpeg_shape(&c,&s) || s.need != need || s.count != 64 ||
            s.nw != 8 || s.nh != (fmt <= 2 ? 16 : 8) ||
            s.cw != 8 || s.ch != (fmt <= 2 ? 31 : 16)) return 1;
    }
    return 0;
}

static int taps(void)
{
    struct mpeg_shape s;
    Block c = intra(3,16,2);
    c.component = 1;
    c.pred = 2;
    reference(&c,1);
    if (mpeg_shape(&c,&s) || s.need != 1 || s.count != 8) return 1;
    BAD(tap[0][0].parity,1); BAD(tap[0][1].dy,1);
    BAD(src[0].fmt,4); BAD(src[0].w,1); BAD(src[0].h,1);
    BAD(src[0].p[1].sid,4); BAD(src[0].p[2].sid,0); BAD(src[1].w,1);
    c = intra(4,16,16);
    c.pred = 1;
    reference(&c,1);
    c.tap[0][0].dx = -32768;
    c.tap[0][0].dy = 32767;
    c.tap[0][1].ref = 2;
    c.src[1] = c.src[0];
    if (mpeg_shape(&c,&s) || s.use_src != 3 || s.need != 1) return 1;
    BAD(tap[0][0].dx,-32769); BAD(tap[0][0].dy,32768);
    BAD(tap[0][1].ref,3); BAD(tap[0][0].parity,1);
    c.tap[0][0] = c.tap[0][1];
    c.src[0] = (GFX2_VideoFrame){0};
    if (mpeg_shape(&c,&s) || s.use_src != 2) return 1;
    BAD(tap[0][0].ref,0);
    c.pred = 4;
    c.tap[0][1].parity = 1;
    c.tap[1][0] = c.tap[0][1];
    c.tap[1][1] = c.tap[0][0];
    if (mpeg_shape(&c,&s) || s.need != 3) return 1;
    BAD(tap[1][1].ref,0); BAD(tap[1][0].parity,0); BAD(tap[0][1].parity,0);
    return 0;
}

static int overlap(void)
{
    struct mpeg_shape s;
    Block c = intra(3,16,32);
    c.dct = c.picture = 1;
    c.pred = 2;
    c.src[0] = c.dst;
    c.tap[0][0] = (GFX2_MpegTap){.ref=1,.parity=1};
    if (mpeg_shape(&c,&s)) return 1;
    BAD(tap[0][0].parity,0); BAD(tap[0][0].parity,2);
    BAD(picture,0); BAD(src[0].p[2].gen,1); BAD(src[0].p[2].sid,9);
    BAD(tap[0][1].ref,1);
    c.pred = 4;
    c.tap[0][1] = c.tap[0][0];
    c.tap[0][0] = (GFX2_MpegTap){.ref=2};
    c.src[1] = c.dst;
    for (int i = 0; i < 3; ++i) c.src[1].p[i].sid += 3;
    if (mpeg_shape(&c,&s)) return 1;
    BAD(src[1],c.dst); BAD(src[1].p[2].sid,1);
    return 0;
}

static int identities, calls;
static int identity(u32 *a, u32 *l, u32 *g)
{
    ++identities;
    *a = *l = *g = 1;
    return 0;
}

static int adapter(u32 a,u32 *g) { return ++calls; }
static int desc(u32 sid,GFX2_SurfaceDesc *d) { return ++calls; }
static int lock(u32 sid,u32 f,void **p,u32 *pitch) { return ++calls; }
static int unlock(u32 sid) { return ++calls; }
static int submit(u32 a,const GFX2_Op *o,u32 n,u32 g,u32 *d,u32 *f) { return ++calls; }
static int wait_f(u32 a,u32 f,u32 ms) { return ++calls; }
static int extended(u32 a,u32 g,const GFX2_ExtHeader *h) { return ++calls; }
static int caps(u32 a,u32 g,u32 code,GFX2_ExtCaps *out) { return ++calls; }

static KernelAPI api = {
    .caller_identity=identity, .gfx2_adapter_gen=adapter, .gfx2_surface_desc=desc,
    .gfx2_lock=lock, .gfx2_unlock=unlock, .gfx2_submit=submit, .gfx2_fence_wait=wait_f,
    .gfx2_extended=extended, .gfx2_ext_caps=caps
};
static const WmGfx wm = {
    .adapter_gen=adapter, .surface_desc=desc, .lock=lock, .unlock=unlock,
    .submit=submit, .fence_wait=wait_f, .extended=extended, .ext_caps=caps
};

static int entry(GX *g, Block *c, int expected, int ids)
{
    identities = calls = 0;
    return gfx2_mpeg_block(g,c) != expected || identities != ids || calls;
}

static int sdk(int user)
{
    GX g = {.owner=&g,.app=1,.ledger=1,.generation=1,.closed=1};
    if (user) g.api = &api;
    else g.wm = &wm;
    Block c = intra(3,16,16);
    if (entry(NULL,&c,OS32_ERR_INVAL,0) || entry(&g,&c,OS32_ERR_STALE,0)) return 1;
    g.closed = 0;
    if (entry(&g,NULL,OS32_ERR_INVAL,user)) return 1;
    for (u32 fmt = 1; fmt <= 5; ++fmt) {
        c = intra(fmt,16,16);
        for (int check = 0; check <= 1; ++check) {
            c.check = check;
            c.coeff[0] = 9;
            if (entry(&g,&c,check ? 0 : OS32_ERR_NOSYS,user)) return 1;
            c.coeff[0] = 8;
            if (entry(&g,&c,OS32_ERR_INVAL,user)) return 1;
        }
    }
    g.app = 2;
    return user && entry(&g,&c,OS32_ERR_STALE,1);
}

void _start(void)
{
    int rc = fields() ? 1 : coefficients() ? 2 : partitions() ? 3 :
             taps() ? 4 : overlap() ? 5 : sdk(1) || sdk(0) ? 6 : 0;
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
}
