#include "../fail.h"
#include "userland/lib/gfx/v2/gx_internal.h"
#include "os32_gfx2_video.h"

KernelAPI *kapi;
static struct gx_queue queue;
static int events, wait_rc, pixel, resident;
static GFX2_VideoUpload upload = {
    .h={99,1}, .f={.p={{31,32}}}, .in={{1,2,3,4}}
};
static GFX2_VideoBlitArgs args = {
    .f={.p={{41,42}}}, .src={1,2,3,4}, .target={5,6,7,8},
    .op=3, .filter=2, .correct=1, .matrix={[11]=17}
};

int gx_op_fallback(GX *g,const GFX2_Op *op)
{
    return OS32_ERR_NOSYS;
}

static int identity(u32 *app,u32 *ledger,u32 *generation)
{
    *app=*ledger=*generation=1;
    return 0;
}

static int submit(u32 a,const GFX2_Op *ops,u32 n,u32 ag,u32 *done,u32 *f)
{
    events=10*events+1;
    *done=n;
    *f=73;
    return a==2 && ag==7 && (n==GFX2_MAX_CMDS || n==1) ? 0 : OS32_ERR_INVAL;
}

static int wait(u32 a,u32 f,u32 dl)
{
    events=10*events+2;
    if (a!=2 || f!=73) return OS32_ERR_INVAL;
    if (!wait_rc) pixel=1;
    return wait_rc;
}

static int extended(u32 a,u32 ag,const GFX2_ExtHeader *h)
{
    events=10*events+3;
    if (a!=2 || ag!=7) return OS32_ERR_INVAL;
    if (h->code==GFX2_EXT_VIDEO_UPLOAD) {
        const GFX2_VideoUpload *u=(const void *)h;
        if (h==&upload.h || h->bytes!=96 || u->check!=upload.check ||
            u->f.p[0].sid!=31 || u->f.p[0].gen!=32 || u->in[0].bytes!=4)
            return OS32_ERR_INVAL;
    } else {
        const GFX2_VideoBlit *b=(const void *)h;
        if (h->code!=GFX2_EXT_VIDEO_BLIT || h->bytes!=148 || b->check!=args.check ||
            b->dst.sid!=51 || b->dst.gen!=52 || b->f.p[0].sid!=41 || b->f.p[0].gen!=42 ||
            b->src.x!=1 || b->target.y!=6 || b->op!=3 || b->filter!=2 ||
            b->correct!=1 || b->matrix[11]!=17) return OS32_ERR_INVAL;
        if (!b->check) pixel=2;
    }
    return 0;
}

static int user_extended(u32 a,u32 ag,const GFX2_ExtHeader *h)
{
    return resident ? OS32_ERR_INVAL : extended(a,ag,h);
}

static int present(u32 a,u32 head,i16 x,i16 y,u16 w,u16 h)
{
    events=-1;
    return OS32_ERR_INVAL;
}

static int caps(u32 a,u32 ag,u32 code,GFX2_ExtCaps *out)
{
    events=-1;
    return OS32_ERR_INVAL;
}

static KernelAPI api={.caller_identity=identity,.gfx2_submit=submit,
    .gfx2_fence_wait=wait,.gfx2_extended=user_extended};
static WmGfx wm={.submit=submit,.fence_wait=wait,.present_draw=present,
    .extended=extended,.ext_caps=caps};

static int exercise(int wm_path,int blit)
{
    GX owner={.kind=GX_OWNER,.owner=&owner,.queue=&queue,.a=2,.ag=7,
              .app=1,.ledger=1,.generation=1,.api=&api,.wm=wm_path ? &wm : NULL};
    GXSurface dst={.gx=&owner,.desc={.sid=51,.gen=52}};
    GX *b;
    resident=wm_path;
    owner.screen=&dst;
    queue=(struct gx_queue){0};
    events=pixel=wait_rc=0;
    if (gfx2_draw_borrow_display(&owner,&b)) FAIL("owner queue setup");
    upload.check=0;
    if (gx_enqueue(&owner,(GFX2_Op){.op=GFX2_OP_FILL},NULL,0) ||
        gfx2_video_upload(b,&upload) || events!=123) FAIL("borrowed video order");
    events=pixel=0;
    for (u32 i=0; i<GFX2_MAX_CMDS; i++)
        if (gx_enqueue(&owner,(GFX2_Op){.op=GFX2_OP_FILL},NULL,0)) FAIL("owner queue setup (enqueue)");

    GX other=owner;
    other.owner=&other;
    dst.gx=&other;
    args.check=upload.check=0;
    if (gfx2_video_blit(b,&dst,&args)!=OS32_ERR_INVAL || events) FAIL("video handle validation");
    other.closed=1;
    if (gfx2_video_blit(b,&dst,&args)!=OS32_ERR_STALE || events) FAIL("video handle validation (closed owner)");
    dst.gx=&owner;
    args.check=upload.check=2;
    if (gfx2_video_upload(b,NULL)!=OS32_ERR_INVAL ||
        gfx2_video_blit(b,&dst,NULL)!=OS32_ERR_INVAL ||
        gfx2_video_upload(b,&upload)!=OS32_ERR_INVAL ||
        gfx2_video_blit(b,&dst,&args)!=OS32_ERR_INVAL || events) FAIL("video handle validation (invalid arguments)");

    args.check=upload.check=1;
    if (gfx2_video_upload(b,&upload) || events!=3 || upload.h.code!=99) FAIL("video check without sync");
    events=0;
    if (gfx2_video_blit(b,&dst,&args) || events!=3) FAIL("video check without sync (blit)");
    events=0;
    if (gfx2_draw_flush(&owner) || events!=1 || queue.count) FAIL("owner queue setup (flush)");
    events=0;
    dst.gx=b;
    if (gfx2_video_blit(&owner,&dst,&args) || events!=3) FAIL("video check without sync (owner)");
    dst.gx=&owner;

    args.check=upload.check=0;
    events=0;
    wait_rc=OS32_ERR_IO;
    if (gfx2_video_upload(b,&upload)!=OS32_ERR_IO || events!=2) FAIL("failed wait stops video");
    events=0;
    if (gfx2_video_blit(b,&dst,&args)!=OS32_ERR_IO || events!=2) FAIL("failed wait stops video (blit)");
    events=wait_rc=0;
    int rc=blit ? gfx2_video_blit(b,&dst,&args) : gfx2_video_upload(b,&upload);
    if (rc || events!=23 || pixel!=(blit ? 2 : 1)) FAIL("borrowed video order (pixels)");
    return 0;
}

void _start(void)
{
    int rc=0;
    for (int i=0; i<4 && !rc; i++) rc=exercise(i/2,i%2);
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}
