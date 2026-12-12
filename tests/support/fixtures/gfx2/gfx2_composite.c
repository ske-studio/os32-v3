#include "ext2d_surface.h"

static const u32 expected[] = {
    0,0x7b441103,0xc1381d2f,0xdf59262c,0xdf492130,0x5d330d02,0x5d230806,
    0x1e110401,0x64151529,0xc148222b,0x7b340c07,0x8226192a,0xff7c2e32
};

static int create(u8 fmt, u32 *sid)
{
    return gfx2_surface_create(device->index, 8, 1, fmt, GFX2_POOL_SYSMEM,
                               GFX2_USE_RENDER2D, sid);
}

static int transfer(u32 sid, u8 *bytes, u32 width, u32 pitch, int get)
{
    GFX2_Op op = {.data=(uptr)bytes, .pitch=pitch};
    if (get) {
        op.op=GFX2_OP_READBACK; op.src=sid; op.sw=width; op.sh=1;
    } else {
        op.op=GFX2_OP_HOSTDATA; op.dst=sid; op.dw=width; op.dh=1;
    }
    return submit(&op, 1);
}

static int matches(u32 dst, u32 want)
{
    u8 got[4];
    if (transfer(dst, got, 1, 4, 1)) return 0;
    for (unsigned i=0; i<4; i++)
        if (got[i] != (u8)(want >> (8*i))) return 0;
    return 1;
}

/* Byte vectors are independent of the host word order and pixel helpers. */
static int public_pixels(void)
{
    u32 src, dst, aux, palette[] = {0, 0x010203};
    u8 indices[8], old[32], got[32], bits = 0x81;
    for (int i=0; i<8; ++i) {
        indices[i] = 1;
        old[4*i] = 1; old[4*i+1] = old[4*i+2] = 2; old[4*i+3] = 255;
    }
    if (gfx2_palette(device->index, 0, 2, palette) ||
        create(GFX2_FMT_INDEX8, &src) || create(GFX2_FMT_ARGB8888, &dst) ||
        transfer(src, indices, 8, 8, 0)) return 8;
    GFX2_Op op = {.op=GFX2_OP_COPY, .src=src, .dst=dst, .sw=8, .sh=1,
                  .dw=8, .dh=1, .rop=GFX2_ROP_SRCCOPY};
    const u8 copied[] = {3,2,1,255};
    kmemset(got, 0xa5, sizeof(got));
    if (submit(&op, 1) || transfer(dst, got, 8, 32, 1)) return 8;
    for (unsigned i=0; i<sizeof(got); ++i)
        if (got[i] != copied[i%4]) return 8;
    op.op=GFX2_OP_ROP4; op.rop=0xaa66; op.data=(uptr)&bits; op.pitch=1;
    if (transfer(dst, old, 8, 32, 0) || submit(&op, 1) ||
        transfer(dst, got, 8, 32, 1)) return 9;
    for (unsigned i=0; i<32; i++) {
        const u8 changed[] = {2,0,3,0};
        if (got[i] != (i<4 || i>=28 ? changed[i%4] : old[i])) return 9;
    }
    if (gfx2_surface_free(src) || create(GFX2_FMT_ARGB8888, &src) ||
        create(GFX2_FMT_A8, &aux)) return 10;
    u8 red[] = {0,0,64,128}, blue[] = {64,0,0,255}, alpha = 128;
    GFX2_Composite c = {.h={GFX2_EXT_COMPOSITE,sizeof(c)}, .src=src, .dst=dst,
        .mask=aux, .mask_kind=GFX2_MASK_A8, .rule=GFX2_RULE_OVER, .w=1, .hgt=1};
    if (transfer(src, red, 1, 4, 0) || transfer(dst, blue, 1, 4, 0) ||
        transfer(aux, &alpha, 1, 1, 0) || execute(&c.h) || !matches(dst, 0xff200030) ||
        gfx2_surface_free(aux) || create(GFX2_FMT_ARGB8888, &aux)) return 10;
    u8 source[] = {13,41,72,168}, dest[] = {47,29,56,193}, mask[] = {53,103,241,187};
    c.mask=aux; c.mask_kind=GFX2_MASK_COMPONENT;
    if (transfer(src, source, 1, 4, 0) || transfer(aux, mask, 1, 4, 0)) return 10;
    for (c.rule=0; c.rule<=GFX2_RULE_ADD; ++c.rule)
        if (transfer(dst, dest, 1, 4, 0) || execute(&c.h) ||
            !matches(dst, expected[c.rule])) return 10;
    return gfx2_surface_free(aux) || gfx2_surface_free(src) || gfx2_surface_free(dst) ? 10 : 0;
}

static int rules(void)
{
    u32 d, src = 0xa848290d, mask;
    u8 src_bytes[4], dst_bytes[4];
    gfx2_px_write(src_bytes,GFX2_FMT_ARGB8888,src);
    gfx2_px_write((u8 *)&mask,GFX2_FMT_ARGB8888,0xbbf16735);
    u32 dst = alias(dst_bytes, 1, 1, GFX2_FMT_ARGB8888, 4, GFX2_ROLE_CLIENT);
    u32 source = alias(src_bytes, 1, 1, GFX2_FMT_ARGB8888, 4, GFX2_ROLE_DISPLAY);
    u32 aux = alias((u8 *)&mask, 1, 1, GFX2_FMT_ARGB8888, 4, GFX2_ROLE_CLIENT);
    GFX2_Composite c = {.h={GFX2_EXT_COMPOSITE,sizeof(c)}, .dst=dst, .src=source,
        .mask=aux, .mask_kind=GFX2_MASK_COMPONENT, .w=1, .hgt=1};
    for (u32 kind = 0; kind < 2; ++kind) {
        c.src_kind = kind;
        c.src = kind ? 0 : source;
        c.solid = kind ? src : 0;
        for (c.rule = 0; c.rule <= GFX2_RULE_ADD; ++c.rule) {
            gfx2_px_write(dst_bytes,GFX2_FMT_ARGB8888,0xc1381d2f);
            if (execute(&c.h) || gfx2_px_read(dst_bytes,GFX2_FMT_ARGB8888) != expected[c.rule]) return 2;
        }
    }
    u8 alpha = 0;
    u32 alpha_sid = alias(&alpha,1,1,GFX2_FMT_A8,1,GFX2_ROLE_DISPLAY);
    const u8 coverages[] = {0,1,127,128,254,255};
    src = 0x80400000;
    gfx2_px_write(src_bytes,GFX2_FMT_ARGB8888,src);
    c.mask = alpha_sid;
    c.mask_kind = GFX2_MASK_A8;
    for (unsigned i=0;i<sizeof(coverages);++i) {
        alpha = coverages[i];
        for (c.rule=0;c.rule<=GFX2_RULE_ADD;++c.rule) {
            gfx2_px_write(dst_bytes,GFX2_FMT_ARGB8888,0xff000040); c.src_kind = GFX2_SRC_SURFACE; c.src=source; c.solid=0;
            if (execute(&c.h)) return 4;
            u32 reference = gfx2_px_read(dst_bytes,GFX2_FMT_ARGB8888);
            gfx2_px_write(dst_bytes,GFX2_FMT_ARGB8888,0xff000040); c.src_kind = GFX2_SRC_SOLID; c.src=0; c.solid=src;
            if (execute(&c.h)) return 4;
            d = gfx2_px_read(dst_bytes,GFX2_FMT_ARGB8888);
            if (d != reference ||
                (alpha == 128 && c.rule == GFX2_RULE_OVER && d != 0xff200030)) return 4;
        }
    }
    c.mask_kind = GFX2_MASK_COMPONENT;
    c.mask = aux;
    for (u32 shift = 0; shift <= 24; shift += 8) {
        gfx2_px_write((u8 *)&mask, GFX2_FMT_ARGB8888, 255u << shift);
        for (c.rule = 0; c.rule <= GFX2_RULE_ADD; ++c.rule) {
            c.src_kind = GFX2_SRC_SURFACE; c.src = source; c.solid = 0;
            gfx2_px_write(dst_bytes, GFX2_FMT_ARGB8888, 0xff000040);
            if (execute(&c.h)) return 4;
            u32 reference = gfx2_px_read(dst_bytes, GFX2_FMT_ARGB8888);
            c.src_kind = GFX2_SRC_SOLID; c.src = 0; c.solid = src;
            gfx2_px_write(dst_bytes, GFX2_FMT_ARGB8888, 0xff000040);
            if (execute(&c.h) || gfx2_px_read(dst_bytes, GFX2_FMT_ARGB8888) != reference) return 4;
        }
    }
    u8 packed[2] = {0}, index = 0xff;
    c.dst = alias(packed, 1, 1, GFX2_FMT_RGB565, 2, GFX2_ROLE_DISPLAY);
    c.rule = GFX2_RULE_OVER; c.mask_kind = GFX2_MASK_A8; c.mask = alpha_sid;
    alpha = 128; c.solid = 0x800f0000;
    if (execute(&c.h) || gfx2_px_read(packed, GFX2_FMT_RGB565) != 0x0800) return 5;
    u32 palette[] = {0x445566, 0x445568};
    if (gfx2_palette(device->index, 0, 2, palette)) return 5;
    c.dst = alias(&index, 1, 1, GFX2_FMT_INDEX8, 1, GFX2_ROLE_DISPLAY);
    c.rule = GFX2_RULE_SRC; c.mask_kind = GFX2_MASK_NONE; c.mask = 0;
    c.solid = 0xff445567;
    if (execute(&c.h) || index != 0) return 5;
    c.mask=aux; c.rule=GFX2_RULE_SRC;
    c.mask_kind = GFX2_MASK_A8;
    if (execute(&c.h) != OS32_ERR_INVAL) return 3;
    c.mask_kind = GFX2_MASK_NONE; c.mask = 0;
    c.solid = 0x01020000;
    if (execute(&c.h) != OS32_ERR_INVAL) return 3;
    return 0;
}

static int argb1555(void)
{
    u8 pixel[2] = {0xff, 0xff};
    u32 dst = alias(pixel, 1, 1, GFX2_FMT_ARGB1555, 2, GFX2_ROLE_CLIENT);
    GFX2_Composite c = {.h={GFX2_EXT_COMPOSITE,sizeof(c)}, .dst=dst,
        .src_kind=GFX2_SRC_SOLID, .rule=GFX2_RULE_SRC, .solid=0x7f7f0000, .w=1, .hgt=1};
    if (execute(&c.h) || gfx2_px_read(pixel, GFX2_FMT_ARGB1555) != 0) return 6;
    c.solid = 0x80800000;
    if (execute(&c.h) || gfx2_px_read(pixel, GFX2_FMT_ARGB1555) != 0xc000) return 6;
    return 0;
}

static int planar_aliases(void)
{
    u8 pixel[4] = {0x5a};
    u32 display = alias(pixel, 1, 1, GFX2_FMT_PLANAR4, 1, GFX2_ROLE_DISPLAY);
    u32 client = alias(pixel, 1, 1, GFX2_FMT_PLANAR4, 1, GFX2_ROLE_CLIENT);
    u32 packed = alias(pixel, 1, 1, GFX2_FMT_ARGB8888, 4, GFX2_ROLE_CLIENT);
    u32 gen = device->gen, fence = device->fence.issued;
    GFX2_Composite c = {.h={GFX2_EXT_COMPOSITE,sizeof(c)}, .w=1, .hgt=1};
    const u32 planar[] = {display, client};
    for (unsigned i = 0; i < sizeof(planar)/sizeof(planar[0]); ++i) {
        c.rule = GFX2_RULE_SRC; c.dst = planar[i];
        c.src_kind = GFX2_SRC_SOLID; c.solid = 0xff000000; c.src = 0;
        if (execute(&c.h) != OS32_ERR_INVAL) return 7;
        c.rule = GFX2_RULE_DST; c.dst = packed;
        c.src_kind = GFX2_SRC_SURFACE; c.solid = 0; c.src = planar[i];
        if (execute(&c.h) != OS32_ERR_INVAL) return 7;
    }
    if (pixel[0] != 0x5a || device->state != GFX2_AD_OK ||
        device->gen != gen || device->fence.issued != fence) return 7;
    return 0;
}

int probe(void)
{
    if (start_provider()) return 1;
    int rc = rules();
    if (!rc) rc = planar_aliases();
    if (!rc) rc = argb1555();
    if (!rc) rc = public_pixels();
    return rc;
}
