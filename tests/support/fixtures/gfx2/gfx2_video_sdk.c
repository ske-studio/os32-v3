#include "gfx2_sdk_display.inc"
#include "os32_gfx2_video.h"

int gx_op_fallback(GX *g,const GFX2_Op *op) { __builtin_trap(); }

/* Y=81,247 with U=90,V=240 gives (255,0,0),(255,193,192).
 * At 2x the interior weights are 1/4,3/4 or 13/64,51/64
 * (Catmull-Rom with repeated endpoints). Correction exchanges R and B. */
static const u32 colors[]={
    0xff0000,0xffc1c0,0xff3030,0xff9190,0xff2727,0xff9a99,
    0x0000ff,0xc0c1ff,0x3030ff,0x9091ff,0x2727ff,0x999aff
};
static const u8 input[5][3][4]={
    {{81,90,247,240}}, {{90,81,240,247}},
    {{81,247},{90},{240}}, {{81,247},{240},{90}}, {{81,247},{90,240}}
};

static void detail(u32 op,u32 fmt,u32 filter,u32 correct)
{
    GFX2_ExtCaps c;
    u32 code=0x10000 + op*256 + fmt*16 + filter + correct*4096;
    check(!api.gfx2_ext_caps(gx.a,gx.ag,code,&c) && !c.hw && !c.now_hw &&
          c.now_sw==1 && c.exact==1,"FAIL video detail\n");
}

static void raw(GFX2_VideoUpload *u)
{
    for (unsigned i=0;i<3 && u->f.p[i].sid;i++) {
        u8 bytes[4]={0};
        u32 done,fence;
        GFX2_Op op={.op=GFX2_OP_READBACK,.src=u->f.p[i].sid,.sh=1,
            .sw=i || u->f.fmt<=2 ? 1 : 2,.data=(uptr)bytes,.pitch=4};
        check(!api.gfx2_submit(gx.a,&op,1,gx.ag,&done,&fence) && done==1 && !fence &&
              !memcmp(bytes,input[u->f.fmt-1][i],u->in[i].bytes),"raw plane");
    }
}

static void render(GFX2_VideoFrame f,unsigned filter,unsigned correct)
{
    static const u8 expected[][4]={{1,2},{1,1,2,2},{1,3,4,2},{1,5,6,2}};
    int x=9, y=8*f.fmt+2*filter+correct, width=filter ? 4 : 2;
    GFX2_VideoBlitArgs b={.f=f,.op=filter ? 3 : 2,.filter=filter,.correct=correct,
        .src={0,0,2,1},.target={x,y,width,1},.check=1};
    if (correct) b.matrix[2]=b.matrix[5]=b.matrix[8]=256;
    detail(b.op,f.fmt,filter,correct);
    check(gfx2_video_blit(&gx,&screen,&b)==GFX2_HOW_SW,"blit query");
    b.check=0;
    check(!gfx2_video_blit(&gx,&screen,&b),"blit");
    for (int i=0;i<width;i++) check(!front(x+i,y),"FAIL premature present\n");
    check(!api.gfx2_present_draw(gx.a,0,x,y,1,1),"partial present");
    for (int i=0;i<width;i++)
        check(front(x+i,y)==(i ? 0 : 1+6*correct),"partial front");
    check(!api.gfx2_present_draw(gx.a,0,x+1,y,width-1,1),"remaining present");
    for (int i=0;i<width;i++)
        check(front(x+i,y)==expected[filter][i]+6*correct,"filtered front");
}

static void exercise(unsigned fmt)
{
    GFX2_VideoAllocation v;
    check(!gfx2_video_create(gx.a,gx.ag,fmt,2,1, GFX2_POOL_SYSMEM, &v),"create");
    GFX2_VideoUpload u={.f=v.frame,.check=1};
    for (unsigned i=0;i<3 && u.f.p[i].sid;i++) {
        unsigned n=fmt<=2 ? 4 : !i || fmt==5 ? 2 : 1;
        u.in[i]=(GFX2_VideoInput){(uptr)input[fmt-1][i],0,n,n};
    }
    detail(1,fmt,0,0);
    check(gfx2_video_upload(&gx,&u)==GFX2_HOW_SW,"upload query");
    u.check=0;
    check(!gfx2_video_upload(&gx,&u),"upload");
    raw(&u);
    for (unsigned k=0;k<=3;k++)
        for (unsigned c=0;c<=1;c++) render(v.frame,k,c);
    u.f.p[0].gen--; /* A stale ref to a still live sid. */
    check(gfx2_video_upload(&gx,&u)==OS32_ERR_STALE,"stale upload");
    u.check=1;
    check(gfx2_video_upload(&gx,&u)==OS32_ERR_STALE,"stale query");
    check(!gfx2_video_free(gx.a,gx.ag,&v),"free");
}

void _start(void)
{
#ifdef SDK_OF
    for (unsigned i=0;i<12;i++)
        for (unsigned j=0;j<3;j++) clut[i+1][j]=colors[i]>>(16-8*j);
#endif
    bind_display();
    check(!gfx2_palette_apply(gx.a,1,12,colors),"palette");
    for (unsigned fmt=1;fmt<=5;fmt++) exercise(fmt);
    passed();
}
