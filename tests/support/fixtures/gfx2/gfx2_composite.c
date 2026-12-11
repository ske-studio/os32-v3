#include "ext2d_surface.h"

static int rules(void)
{
    static const u32 expected[] = {
        0,0x7b441103,0xc1381d2f,0xdf59262c,0xdf492130,0x5d330d02,0x5d230806,
        0x1e110401,0x64151529,0xc148222b,0x7b340c07,0x8226192a,0xff7c2e32
    };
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
    return rc;
}
