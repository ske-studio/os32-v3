#include "pixel_surface.h"

static u8 src[9][12], dst[9][12], got[9][16], color[36];
static u32 a, b;

static GFX2_Op read_op(u32 sid, u32 w, u32 h, void *out, u32 pitch)
{
    return (GFX2_Op){.op=GFX2_OP_READBACK,.src=sid,.sw=w,.sh=h,.data=(uptr)out,.pitch=pitch};
}

static int truth(void)
{
    /* Each bit position supplies one distinct (P,S,D) triple. */
    GFX2_Op ops[]={
        {.op=GFX2_OP_FILL,.dst=a,.dw=1,.dh=1,.fg.v=0xcc,.rop=0xf0},
        {.op=GFX2_OP_FILL,.dst=b,.dw=1,.dh=1,.fg.v=0xaa,.rop=0xf0},
        {.op=GFX2_OP_COPY,.src=a,.dst=b,.sw=1,.sh=1,.dw=1,.dh=1,.fg.v=0xf0},
        read_op(b,1,1,got,16)
    };
    for (u32 rop=0;rop<256;++rop) {
        ops[2].rop=rop;
        if (submit(ops,4) || got[0][0]!=rop) return 2;
    }
    return 0;
}

static int pattern(void)
{
    u8 bits[8]={0x80,0,0,0,0,0,0,1};
    GFX2_Op ops[]={
        {.op=GFX2_OP_SET_PATTERN,.data=(uptr)bits,.fg.v=0x71,.bg.x=GFX2_CX_TRANSPARENT},
        {.op=GFX2_OP_FILL,.dst=b,.dw=9,.dh=9,.rop=0xf0,.fg.v=0x11},
        {.op=GFX2_OP_FILL,.dst=b,.dw=9,.dh=9,.flags=GFX2_F_PAT,.rop=0xf0},
        read_op(b,9,9,got,16)
    };
    if (submit(ops,4)) return 3;
    for (int y=0;y<9;++y) for (int x=0;x<9;++x) {
        int set=(x==7 && y==7) || ((x==0||x==8) && (y==0||y==8));
        if (got[y][x]!=(set ? 0x71 : 0x11)) return 3;
    }
    return 0;
}

static int keyed(void)
{
    u32 pal[]={0,0x010203,0x010203,0x010205};
    if (gfx2_palette(device->index,0,4,pal)) return 1;
    u8 pixels[2][7]={{1,2,3,1,99,99,99},{2,1,2,3,99,99,99}};
    u8 old[2][7]={{2,2,1,3,88,88,88},{2,1,1,2,88,88,88}};
    u8 want[2][4]={{2,2,1,3},{2,1,1,3}};
    GFX2_Op ops[]={
        {.op=GFX2_OP_HOSTDATA,.dst=a,.dw=4,.dh=2,.pitch=7,.data=(uptr)pixels},
        {.op=GFX2_OP_HOSTDATA,.dst=b,.dw=4,.dh=2,.pitch=7,.data=(uptr)old},
        {.op=GFX2_OP_COPY,.src=a,.dst=b,.rop=0xcc,.sw=4,.dw=4,.sh=2,.dh=2,
         .flags=GFX2_F_SRCKEY|GFX2_F_DSTKEY,.skey={1,1},.dkey={2,2}},
        read_op(b,4,2,got,16)
    };
    kmemset(got,0xe7,sizeof(got));
    if (submit(ops,4)) return 4;
    for (int y=0;y<2;++y) for (int x=0;x<16;++x)
        if (got[y][x]!=(x<4 ? want[y][x] : 0xe7)) return 4;
    return 0;
}

static int formats(void)
{
    u32 c=alias(color,9,1,GFX2_FMT_ARGB8888,36,GFX2_ROLE_CLIENT);
    u32 result[8], old=0xff020201, index=1;
    u8 mask=0x81;
    GFX2_Op ops[]={
        {.op=GFX2_OP_FILL,.dst=a,.dw=8,.dh=1,.rop=0xf0,.fg.v=1},
        {.op=GFX2_OP_FILL,.dst=c,.dw=8,.dh=1,.rop=0xf0,.fg.v=old},
        {.op=GFX2_OP_COPY,.src=a,.dst=c,.rop=0xcc,.sw=8,.dw=8,.sh=1,.dh=1},
        read_op(c,8,1,result,32)
    };
    if (submit(ops,4) || result[0]!=0xff010203) return 5;
    ops[2].op=GFX2_OP_ROP4; ops[2].rop=0xaa66; ops[2].pitch=1; ops[2].data=(uptr)&mask;
    if (submit(ops,4)) return 5;
    for (u32 i=0;i<8;++i) if (result[i]!=(i==0||i==7 ? 0x00030002 : old)) return 5;
    /* The middle blue value ties with index 3. Indices 1 and 2 also tie. */
    ops[0]=(GFX2_Op){.op=GFX2_OP_FILL,.dst=c,.dw=1,.dh=1,.rop=0xf0,.fg.v=0xff010204};
    ops[1]=(GFX2_Op){.op=GFX2_OP_COPY,.src=c,.dst=b,.rop=0xcc,.sw=1,.dw=1,.sh=1,.dh=1};
    ops[2]=read_op(b,1,1,&index,1); index=0;
    return submit(ops,3) || index!=1 ? 6 : 0;
}

static int scaled(void)
{
    u8 luma[2]={0,200}, gray[3]={99,99,99}, result[3]={0,0,77};
    u32 l=alias(luma,2,1,GFX2_FMT_L8,2,GFX2_ROLE_CLIENT);
    u32 g=alias(gray,3,1,GFX2_FMT_L8,3,GFX2_ROLE_DISPLAY);
    GFX2_Op ops[]={
        {.op=GFX2_OP_STRETCH,.rop=0xcc,.flags=GFX2_F_FILTER,.src=l,.dst=g,
         .sw=2,.sh=1,.dx=-1,.dw=3,.dh=1},
        read_op(g,2,1,result,3)
    };
    if (submit(ops,2) || result[0]!=100 || result[1]!=200 || result[2]!=77) return 7;
    ops[0].dx=0;
    ops[1].sw=3;
    if (submit(ops,2) || result[0]!=0 || result[1]!=100 || result[2]!=200) return 7;
    u8 premul[4]={0,0,15,128}, black[2]={0}, rgb[2]={0};
    u32 s=alias(premul,1,1,GFX2_FMT_ARGB8888,4,GFX2_ROLE_CLIENT);
    u32 d=alias(black,1,1,GFX2_FMT_RGB565,2,GFX2_ROLE_DISPLAY);
    ops[0]=(GFX2_Op){.op=GFX2_OP_ALPHA,.flags=GFX2_F_ALPHA_PIXEL,.src=s,.dst=d,
                      .sw=1,.sh=1,.dw=1,.dh=1,.fg.x=128};
    ops[1]=read_op(d,1,1,rgb,2);
    return submit(ops,2) || rgb[0]!=0 || rgb[1]!=8 ? 8 : 0;
}

void _start(void)
{
    int rc=start_provider();
    if (!rc) {
        a=alias(src[0],9,9,GFX2_FMT_INDEX8,12,GFX2_ROLE_CLIENT);
        b=alias(dst[0],9,9,GFX2_FMT_INDEX8,12,GFX2_ROLE_DISPLAY);
        rc=truth();
    }
    if (!rc) rc=keyed();
    if (!rc) rc=pattern();
    if (!rc) rc=formats();
    if (!rc) rc=scaled();
    __asm__ volatile("int $0x80" : : "a"(1),"b"(rc));
    __builtin_unreachable();
}
