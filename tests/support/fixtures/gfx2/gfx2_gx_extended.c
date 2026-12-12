/* F-3a/F-3d. Reuse the F-1a provider and its sparse write/dirty/LOST oracle. */
#define GFX2_GX_EXTENDED_FIXTURE
#include "gfx2_transfer_edges.c"
#include "userland/lib/gfx/v2/gx_internal.h"

#ifndef __PPC__
void *memcpy(void *, const void *, u32) __attribute__((alias("kmemcpy")));
void *memset(void *, int, u32) __attribute__((alias("kmemset")));
#endif

static u32 tile[12];
void *malloc(__SIZE_TYPE__ n) { __builtin_trap(); }
void *calloc(__SIZE_TYPE__ n, __SIZE_TYPE__ size) { return n*size<=sizeof(tile) ? tile : NULL; }
void free(void *p) {}

static int calls, users, left, right, fallbacks, result, through_hal, bad;
static int stage, wait_rc;
static const GFX2_ExtHeader *original, *expected;
static GX *caller;

static int same(const GFX2_ExtHeader *cmd)
{
    if (cmd == original || cmd->bytes != expected->bytes) return 0;
    for (u32 i=0; i<cmd->bytes; ++i)
        if (((const u8 *)cmd)[i] != ((const u8 *)expected)[i]) return 0;
    return 1;
}

int __real_gx_ext_fallback(GX *, const GFX2_ExtHeader *);
int __wrap_gx_ext_fallback(GX *g, const GFX2_ExtHeader *cmd)
{
    ++fallbacks;
    if (g != caller || !same(cmd)) bad=1;
    return __real_gx_ext_fallback(g, cmd);
}

static int check_edge(u32 a, u32 gen, const GFX2_Op *o, u32 *how)
{
    *how=GFX2_HOW_SW;
    return 0;
}
static u32 transfers;
static int send(u32 a, const GFX2_Op *ops, u32 n, u32 gen, u32 *done, u32 *f)
{
    if (ops->op==GFX2_OP_READBACK || ops->op==GFX2_OP_HOSTDATA) {
        int get=ops->op==GFX2_OP_READBACK;
        if (stage || n!=1 || get!=(transfers%2==0) || (get?ops->src:ops->dst)!=3) bad=1;
        if ((get?ops->sw:ops->dw)!=(through_hal?6:2) ||
            (get?ops->sh:ops->dh)!=(through_hal?2:1)) return OS32_ERR_IO;
        ++transfers;
        for (u32 i=0; i<(get?ops->sw*ops->sh:ops->dw*ops->dh); ++i) {
            if (through_hal) {
                u8 *row=(u8 *)ops->data;
                if (get) row[i]=0x45;
                else if (row[i]!=0x4a) bad=1;
                continue;
            }
            u32 *v=(u32 *)ops->data;
            if (get) gfx2_px_write((u8 *)(v+i),GFX2_FMT_XRGB8888,0x12345678);
            else if (gfx2_px_read((u8 *)(v+i),GFX2_FMT_XRGB8888)!=0x12345679) bad=1;
        }
        *f=0;
        *done=1;
        return 0;
    }
    if (stage != 1 || a != 5 || gen != 17 || n != 1 || ops->op != GFX2_OP_FILL) bad=1;
    stage=2;
    *done=n;
    *f=43;
    return 0;
}
static int finish(u32 a, u32 f, u32 deadline)
{
    if (stage != 2 || a != 5 || f != 43) bad=1;
    stage=0;
    return wait_rc;
}
static int present(u32 a, u32 h, i16 x, i16 y, u16 w, u16 height) { return ++left; }
static int caps(u32 a, u32 gen, u32 code, GFX2_ExtCaps *out) { return ++right; }
static int wm_ext(u32 a, u32 gen, const GFX2_ExtHeader *cmd)
{
    ++calls;
    if (stage || a != caller->a || gen != caller->ag || !same(cmd)) bad=1;
    return through_hal ? gfx2_extended(a, gen, cmd) : result;
}
static int identity(u32 *id, u32 *ledger, u32 *gen)
{
    *id=1; *ledger=2; *gen=3;
    return 0;
}
static int user_ext(u32 a, u32 gen, const GFX2_ExtHeader *cmd)
{
    ++users;
    if (a != 6 || gen != 19 || !same(cmd)) bad=1;
    return result;
}

static const WmGfx wm={.submit=send, .check_actual=check_edge, .fence_wait=finish, .present_draw=present,
                       .extended=wm_ext, .ext_caps=caps};
static KernelAPI api={.caller_identity=identity, .gfx2_extended=user_ext};
static struct gx_queue queue;
static GX owner={.wm=&wm, .owner=&owner, .a=5, .ag=17, .queue=&queue};
static GX borrow={.wm=&wm, .owner=&owner, .kind=GX_BORROW, .a=5, .ag=17};
static GX user={.api=&api, .owner=&user, .a=6, .ag=19, .queue=&queue,
                .app=1, .ledger=2, .generation=3};
static GXSurface dst={.gx=&owner, .desc={.sid=3,.w=6,.h=2,.fmt=GFX2_FMT_XRGB8888}};
static GXSurface src={.gx=&borrow, .desc={.sid=1}};
static GXSurface mask={.gx=&owner, .desc={.sid=2}};

static int issue(GX *g, GXSurface *d, GXSurface *s, GXSurface *m,
                 const GFX2_ExtHeader *h, const GFX2_ExtHeader *bound)
{
    calls=users=left=right=fallbacks=0;
    original=h;
    expected=bound;
    caller=g;
    return gfx2_draw_extended(g,d,s,m,h);
}

static int dispatched(int user_call, int t)
{
    return !bad && !left && !right && calls == !user_call && users == user_call && fallbacks == t;
}

static int rejected(GXSurface *d, GXSurface *s, GXSurface *m, const GFX2_ExtHeader *h)
{
    return issue(&owner,d,s,m,h,h) == OS32_ERR_INVAL && stage == 1 &&
           !calls && !users && !left && !right && !fallbacks && !bad;
}

static int dispatch(void)
{
    GFX2_MaskedRop r={.h={1,sizeof(r)}, .planemask=15,
        .op={.op=GFX2_OP_FILL,.rop=GFX2_ROP_PATCOPY,.dw=2,.dh=1,.fg.v=9}};
    GFX2_MaskedRop bound=r;
    bound.op.dst=3;
    stage=1;
    if (gfx2_draw_fill(&dst,(GXRect){0,0,2,1},(GXColor){GX_COLOR_ARGB,0xff112233}) ||
        issue(&borrow,&dst,NULL,NULL,&r.h,&bound.h) || !dispatched(0,0) || r.op.dst) return 1;

    GFX2_Composite c={.h={2,sizeof(c)},.mask_kind=GFX2_MASK_A8,.rule=GFX2_RULE_OVER,.w=3,.hgt=1};
    GFX2_Composite b=c;
    b.dst=3; b.src=1; b.mask=2;
    GXSurface ud={.gx=&user,.desc={.sid=3}}, us={.gx=&user,.desc={.sid=1}}, um={.gx=&user,.desc={.sid=2}};
    result=OS32_ERR_BUSY;
    if (issue(&user,&ud,&us,&um,&c.h,&b.h)!=result || !dispatched(1,0) ||
        c.dst || c.src || c.mask) return 2;

    /* All rejections must leave this fill queued (stage 1) until the next valid call. */
    stage=1;
    if (gfx2_draw_fill(&dst,(GXRect){0,0,2,1},(GXColor){GX_COLOR_ARGB,0xff112233})) return 3;
    GXSurface stale={.gx=&owner,.screen=1,.desc={.sid=4}};
    if (!rejected(NULL,NULL,NULL,&r.h) || !rejected(&dst,&src,NULL,&r.h) ||
        !rejected(&dst,NULL,&mask,&r.h) || !rejected(&ud,NULL,NULL,&r.h) ||
        !rejected(&stale,NULL,NULL,&r.h) || !rejected(&dst,NULL,&mask,&c.h) ||
        !rejected(&dst,&src,NULL,&c.h) || !rejected(&dst,&us,&mask,&c.h) ||
        !rejected(&dst,&src,&um,&c.h)) return 3;
    r.op.dst=3;
    if (!rejected(&dst,NULL,NULL,&r.h)) return 3;
    r.op.dst=0; r.op.src=1;
    if (!rejected(&dst,NULL,NULL,&r.h)) return 3;
    r.op.src=0; r.op.op=GFX2_OP_COPY;
    if (!rejected(&dst,NULL,NULL,&r.h)) return 3;
    r.op.op=GFX2_OP_FILL;
    c.mask=2;
    if (!rejected(&dst,&src,&mask,&c.h)) return 3;
    c.mask=0; c.src=1;
    if (!rejected(&dst,&src,&mask,&c.h)) return 3;
    c.src=0; c.dst=3;
    if (!rejected(&dst,&src,&mask,&c.h)) return 3;
    c.dst=0; c.mask_kind=GFX2_MASK_NONE;
    if (!rejected(&dst,&src,&mask,&c.h)) return 3;
    c.src_kind=GFX2_SRC_SOLID;
    if (!rejected(&dst,&src,NULL,&c.h)) return 3;
    GFX2_ExtHeader short_cmd={1,8};
    if (!rejected(&dst,NULL,NULL,&short_cmd)) return 3;
    short_cmd.code=2;
    if (!rejected(&dst,NULL,NULL,&short_cmd)) return 3;

    owner.surfaces=&dst;
    const int errors[]={OS32_ERR_STALE,OS32_ERR_NOSPC,OS32_ERR_INVAL,OS32_ERR_NOSYS};
    for (unsigned i=0; i<4; ++i) {
        result=errors[i];
        if (issue(&owner,&dst,NULL,NULL,&r.h,&bound.h)!=(i==3?0:result) ||
            transfers!=(i==3?2:0) || !dispatched(0,result==OS32_ERR_NOSYS)) return 4;
    }
    stage=1;
    wait_rc=OS32_ERR_NOSYS;
    if (gfx2_draw_fill(&dst,(GXRect){0,0,2,1},(GXColor){GX_COLOR_ARGB,0xff112233}) ||
        issue(&owner,&dst,NULL,NULL,&r.h,&bound.h)!=wait_rc ||
        stage || bad || calls || fallbacks) return 5;
    stage=2;
    wait_rc=0;
    result=0;
    if (issue(&owner,&dst,NULL,NULL,&r.h,&bound.h) || !dispatched(0,0)) return 5;
    return 0;
}

static int sdk_sparse(const GFX2_ExtHeader *raw)
{
    if (raw->code==GFX2_EXT_MASKED_ROP) {
        GFX2_MaskedRop m=*(const GFX2_MaskedRop *)raw;
        m.op.src=m.op.dst=0;
        return issue(&owner,&dst,&src,NULL,&m.h,raw);
    }
    GFX2_Composite c=*(const GFX2_Composite *)raw;
    c.dst=c.mask=0;
    return issue(&owner,&dst,NULL,&mask,&c.h,raw);
}

int probe(void)
{
    int rc=dispatch();
    if (rc) return rc;
    static const GfxMode mode={.width=640,.height=480,.format=GFX2_FMT_INDEX8};
    trident.modes=&mode; trident.mode_count=1;
    through_hal=1;
    dst.desc.fmt=GFX2_FMT_INDEX8;
    owner.a=borrow.a=0;
    owner.ag=borrow.ag=1;
    const int errors[]={0,OS32_ERR_NOSYS,OS32_ERR_NOSPC,OS32_ERR_IO};
    for (int i=0; i<4; ++i)
        for (int over=0; over<=1; ++over)
            if (sparse(over,errors[i],0,sdk_sparse) || !dispatched(0,0) ||
                live || damaged || pending) return 6;

    setup();
    refused=1;
    GFX2_MaskedRop m={.h={1,sizeof(m)},.planemask=15,.op={.op=GFX2_OP_FILL,
        .dw=6,.dh=2,.fg.v=10,.rop=GFX2_ROP_PATCOPY}};
    GFX2_MaskedRop bound=m;
    bound.op.dst=3;
    if (issue(&owner,&dst,NULL,NULL,&m.h,&bound.h) || transfers!=4 ||
        !dispatched(0,1) || reads || writes || queries!=3 || dev->state!=GFX2_AD_OK) return 7;
    return 0;
}
