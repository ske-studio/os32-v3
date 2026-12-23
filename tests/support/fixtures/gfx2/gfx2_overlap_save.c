#define GFX2_WIDE_SYNC
#include "../fail.h"
#include "pixel_surface.h"

static u8 rows[5][8];
enum { WIDTH = 4098 };
static u32 wide[WIDTH];

static unsigned writes;
int gfxsync_read_rows(GfxSyncCtx *ctx,u32 x,u32 y,u32 w,u32 h,u8 *data,u32 pitch)
{
    if (y || h!=1 || x+w>WIDTH || w*4>GFX2_SW_ROW_BYTES || pitch!=w*4) return OS32_ERR_INVAL;
    kmemcpy(data, wide+x, pitch);
    return 0;
}
int gfxsync_write_rows(GfxSyncCtx *ctx,u32 x,u32 y,u32 w,u32 h,const u8 *data,u32 pitch)
{
    if (y || h!=1 || x+w>WIDTH || w*4>GFX2_SW_ROW_BYTES || pitch!=w*4) return OS32_ERR_INVAL;
    kmemcpy(wide+x, data, pitch);
    ++writes;
    return 0;
}

static int vertical(void)
{
    u32 low = alias(rows[0], 8, 4, GFX2_FMT_INDEX8, 8, GFX2_ROLE_CLIENT);
    u32 high = alias(rows[1], 8, 4, GFX2_FMT_INDEX8, 8, GFX2_ROLE_DISPLAY);
    GFX2_Op op = {.op=GFX2_OP_COPY, .src=low, .dst=high, .sw=8, .dw=8,
                  .sh=4, .dh=4, .rop=GFX2_ROP_SRCCOPY};
    for (int reverse = 0; reverse < 2; ++reverse) {
        for (u32 y=0; y<5; ++y) for (u32 x=0; x<8; ++x) rows[y][x]=8*y+x;
        if (submit(&op, 1)) FAIL("probe exit 1");
        for (u32 y=0; y<4; ++y) for (u32 x=0; x<8; ++x)
            if (rows[y+!reverse][x] != (y+reverse)*8+x) FAIL("backing row direction");
        op.src = high;
        op.dst = low;
    }
    GFX2_Op ops[2] = {
        {.op=GFX2_OP_FILL, .dst=low, .rop=GFX2_ROP_PATCOPY, .dw=8, .dh=1, .fg.v=0x72},
        {.op=GFX2_OP_STRETCH, .src=low, .dst=high, .rop=GFX2_ROP_SRCCOPY,
         .sw=8, .sh=2, .dw=8, .dh=4}
    };
    for (int alpha=0; alpha<2; ++alpha) {
        if (alpha) { ops[1].op=GFX2_OP_ALPHA; ops[1].rop=0; ops[1].fg.x=255; }
        u32 gray[256];
        for (u32 i=0; i<256; ++i) gray[i]=0x010101u*i;
        if (gfx2_palette(device->index, 0, 256, gray)) FAIL("probe exit 1 palette");
        kmemset(rows, 0x11, sizeof(rows));
        deny_alloc=1;
        if (submit(ops,2)!=OS32_ERR_NOSPC) FAIL("scratch failure before issue");
        for (u32 i=0; i<sizeof(rows); ++i) if (((u8 *)rows)[i]!=0x11) FAIL("scratch failure before issue (vertical bytes)");
        deny_alloc=0;
        if (submit(ops,2)) FAIL("snapshot after preceding fill (submit)");
        for (u32 y=0; y<5; ++y) for (u32 x=0; x<8; ++x)
            if (rows[y][x] != (y<3 ? 0x72 : 0x11)) FAIL("snapshot after preceding fill");
    }
    return 0;
}

static int horizontal(void)
{
    u32 sid=alias((u8 *)wide, WIDTH, 1, GFX2_FMT_XRGB8888, sizeof(wide), GFX2_ROLE_CLIENT);
    GFX2_Op op={.op=GFX2_OP_COPY,.rop=GFX2_ROP_SRCCOPY,.src=sid,.dst=sid,
                .dx=1,.sw=WIDTH-1,.dw=WIDTH-1,.sh=1,.dh=1};
    GfxSyncCtx direct={GFXSYNC_DIRECT};
    if (gfx2_sync_publish(device->kind,0,&direct)) FAIL("wide horizontal overlap (publish)");
    op.sw=op.dw=4096;
    if (submit(&op,1) || writes!=1) FAIL("wide horizontal overlap (first write)");
    op.sw=op.dw=WIDTH-1;
    for (int kind=0; kind<3; ++kind) {
        for (u32 i=0;i<WIDTH;++i) wide[i]=0xff000000u+i;
        if (kind==1) { op.flags=GFX2_F_SRCKEY; op.skey.v=op.skey.x=0xff000003u; }
        if (kind==2) { op.flags=0; op.skey.v=op.skey.x=0; op.rop=0x66; }
        writes=0;
        if (submit(&op,1) || (kind==0 && writes!=2)) FAIL("wide horizontal overlap");
        for (u32 i=1;i<WIDTH;++i) {
            u32 old=0xff000000u+i, src=old-1;
            u32 want=kind==2 ? old^src : kind==1 && i==4 ? old : src;
            if (wide[i]!=want) FAIL("wide horizontal overlap (pixels)");
        }
    }
    return 0;
}

static int mask_overlap(void)
{
    enum { PITCH = 24, MASK_WIDTH = 16, HEIGHT = 3 };
    static u8 dst[HEIGHT][PITCH], src[HEIGHT][PITCH];
    u32 dest = alias(dst[0], PITCH, HEIGHT, GFX2_FMT_INDEX8, PITCH, GFX2_ROLE_CLIENT);
    u32 source = alias(src[0], PITCH, HEIGHT, GFX2_FMT_INDEX8, PITCH, GFX2_ROLE_DISPLAY);
    GFX2_Op ops[] = {
        {.op=GFX2_OP_FILL, .dst=dest, .dx=1, .dy=1, .dw=2, .dh=2, .rop=GFX2_ROP_PATCOPY, .fg.v=0x7f},
        {.op=GFX2_OP_ROP4, .dst=dest, .src=source, .dw=MASK_WIDTH, .dh=HEIGHT,
         .sw=MASK_WIDTH, .sh=HEIGHT, .rop=0x00cc, .flags=GFX2_F_CLIP,
         .cx=1, .cy=1, .cw=12, .ch=2, .data=(uptr)&dst[0][1], .pitch=PITCH}
    };
    kmemset(dst, 0x11, sizeof(dst));
    kmemset(src, 0xa5, sizeof(src));
    deny_alloc = 1;
    if (submit(ops, 2) != OS32_ERR_NOSPC) FAIL("scratch failure before issue (mask submit)");
    for (u32 y = 0; y < HEIGHT; ++y)
        for (u32 x = 0; x < PITCH; ++x)
            if (dst[y][x] != 0x11) FAIL("scratch failure before issue (mask bytes)");
    deny_alloc = 0;
    if (submit(ops, 2)) FAIL("overlapping mask after preceding fill (submit)");
    for (u32 y = 0; y < HEIGHT; ++y)
        for (u32 x = 0; x < PITCH; ++x) {
            u8 want = 0x11;
            if (y && x >= 1 && x <= 12) want = x == 8 ? 0 : 0xa5;
            if (dst[y][x] != want) FAIL("overlapping mask after preceding fill");
        }
    return 0;
}

void _start(void)
{
    if (start_provider()) FAIL("probe exit 1 provider");
    int rc=vertical();
    if (!rc) rc=mask_overlap();
    if (!rc) rc=horizontal();
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
    __builtin_unreachable();
}
