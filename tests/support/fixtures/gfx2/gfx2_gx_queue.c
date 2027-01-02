/* Queue service order with real SDK fallback and visible HAL SW. */
#include "gx_provider.h"

/* One display, one borrower and one private surface for the whole probe. */
static u32 arena[8192], used;
void *malloc(size_t n)
{
    u32 words = (n + 3) / 4;
    if (words > sizeof(arena)/sizeof(*arena) - used) return NULL;
    used += words;
    return arena + used - words;
}
void *calloc(size_t n, size_t size) { return malloc(n * size); }
void free(void *p) {}
static GX *owner, *borrow;
static GXSurface *screen, *other;
static const GXColor ink={GX_COLOR_INDEX,5}, key={GX_COLOR_INDEX,3};
static const GXRect pair={0,0,2,1};
static u8 src[9000];
static u32 src_sid;
static u32 identities, caller=1;
static int bad;

static int no_config(const char *key, char *out, u32 cap) { return 0; }
static int identity(u32 *app,u32 *ledger,u32 *gen)
{
    identities++;
    *app=caller; *ledger=2; *gen=3;
    return 0;
}
static int enter(u32 mode,u32 *a,u32 *ag) { *a=device->index; *ag=device->gen; return 0; }
static int session(u32 a,GFX2_SessionInfo *s)
{
    *s=(GFX2_SessionInfo){.adapter_gen=device->gen,.transfer_fmt=GFX2_FMT_INDEX8};
    return 0;
}
static int caps(u32 a,GFX2_Caps *c,u32 n) { *c=(GFX2_Caps){.heads=1}; return 0; }
static int head(u32 a,u32 h,GFX2_HeadInfo *i) { *i=(GFX2_HeadInfo){.attached=1}; return 0; }
static int draw(u32 a,u32 h,u32 role,u32 *sid) { *sid=src_sid; return 0; }
static int palette(u32 a,u32 first,u32 n,u32 *rgb) { return 0; }
static int generation(u32 a,u32 *ag) { bad=1; return OS32_ERR_STALE; }
static int query(u32 a,u32 *c,u32 *f) { bad=1; return OS32_ERR_IO; }

/* Every callback consumes exactly one expected event. x identifies the first
 * command, including in a suffix submitted after an accepted prefix. */
struct step { char kind; int rc; u32 x, n, done, fence, how; };
#define SEND(x,n,d,f,r) {'S',r,x,n,d,f,0}
#define WAIT(f,r) {'W',r,0,0,0,f,0}
#define CHECK(h,r) {'C',r,1,0,0,0,h}
#define BAND(r) {'T',r,1,0,0,0,0}
#define TRANSFERS BAND(0),{.kind='U'},{.kind='U'},{.kind='G'},{.kind='D'}
#define PRESENT {'P',0,0,0,0,0,0}
static const struct step *next;
static u8 pending;
static int keyed, input, real_sw;
static const struct step *take(char kind)
{
    if (next->kind!=kind) {
        static const struct step error={.rc=OS32_ERR_INVAL};
        bad=1;
        return &error;
    }
    return next++;
}
static int complete(void) { return !bad && !next->kind; }

static int is_copy(const GFX2_Op *op)
{
    return op->op==GFX2_OP_COPY && op->flags==GFX2_F_SRCKEY && op->rop==GFX2_ROP_SRCCOPY &&
           op->src==src_sid && op->dst==other->desc.sid && op->skey.v==3 && op->skey.x==3 &&
           op->sx==0 && op->dx==1 && op->dw==2 && op->sw==2 && op->sh==1 && op->dh==1;
}

static int sdk_submit(u32 a,const GFX2_Op *ops,u32 n,u32 ag,u32 *done,u32 *f)
{
    if (!input && n==1 && (ops->op==GFX2_OP_READBACK || ops->op==GFX2_OP_HOSTDATA)) {
        u8 *data=(u8 *)ops->data;
        if (ops->op==GFX2_OP_READBACK) {
            take('G');
            if (pending || ops->src!=src_sid || ops->sw!=2 || ops->sh!=1) return bad=1;
            data[0]=src[0]; data[1]=3;
        } else {
            take('D');
            if (ops->dst!=other->desc.sid || ops->dx!=1 || ops->dw!=1 ||
                ops->dh!=1 || *data!=src[0]) return bad=1;
        }
        *done=1;
        return 0;
    }
    const struct step *s=take('S');
    if (a!=device->index || ag!=device->gen || n!=s->n || *done || *f) return bad=1;
    for (u32 i=0; i<n; ++i) {
        const GFX2_Op *op=ops+i;
        if (op->dx!=s->x+i) return bad=1;
        if (input) {
            const u8 *data=(const u8 *)op->data;
            if (!op->dx) {
                if (op->op!=GFX2_OP_HOSTDATA || op->pitch!=8192 || op->dw!=8192) return bad=1;
                for (u32 j=0; j<8192; j++) if (data[j]!=(u8)(j+1)) return bad=1;
            } else if (op->op!=GFX2_OP_MONO || op->pitch!=1 || *data!=0x81) return bad=1;
        } else if (keyed && op->dx==1) {
            if (!is_copy(op) || (n==1 && pending)) return bad=1;
        } else if (op->op!=GFX2_OP_FILL || op->dst!=src_sid || op->fg.v!=5) return bad=1;
    }
    if (real_sw && n==1) {
        int rc=gfx2_submit(a,ops,n,ag,done,f);
        if (rc!=s->rc || *done!=s->done || *f!=s->fence) bad=1;
        return rc;
    }
    if (!input && s->done && s->x==0 && s->fence) {
        pending=ops[0].fg.v;
        if (real_sw) device->fence.issued=s->fence;
    }
    *done=s->done; *f=s->fence;
    return s->rc;
}
static int wait(u32 a,u32 f,u32 deadline)
{
    const struct step *s=take('W');
    if (a!=device->index || f!=s->fence) bad=1;
    if (real_sw && pending && gfx2_fence_wait(a,f,deadline)) bad=1;
    if (!s->rc && pending) { src[0]=pending; pending=0; }
    return s->rc;
}
static int actual(u32 a,u32 ag,const GFX2_Op *op,u32 *how)
{
    if (op->op==GFX2_OP_READBACK || op->op==GFX2_OP_HOSTDATA) {
        *how=GFX2_HOW_SW;
        return take(op->op==GFX2_OP_READBACK?'T':'U')->rc;
    }
    const struct step *s=take('C');
    if (a!=device->index || ag!=device->gen || !is_copy(op) || pending) bad=1;
    if (real_sw) {
        int rc=gfx2_check_actual(a,ag,op,how);
        if (rc || *how!=s->how) bad=1;
        return rc;
    }
    *how=s->how;
    return s->rc;
}
static int present(u32 a,u32 h,i16 x,i16 y,u16 w,u16 height)
{
    if (pending || src[0]!=5) bad=1;
    return take('P')->rc;
}
static KernelAPI api={
    .caller_identity=identity,.bootcfg_get=no_config, .gfx2_display_enter=enter,.gfx2_session_info=session,
    .gfx2_caps=caps,.gfx2_head_info=head,.gfx2_screen_surface=draw,.gfx2_surface_desc=gfx2_surface_desc,
    .gfx2_surface_create=gfx2_surface_create,.gfx2_palette_get=palette,.gfx2_present_draw=present,
    .gfx2_adapter_gen=generation,.gfx2_fence_query=query,.gfx2_fence_wait=wait,
    .gfx2_submit=sdk_submit,.gfx2_check_actual=actual
};
KernelAPI *kapi=&api;

static int fill(int x) { return gfx2_draw_fill(screen,(GXRect){x,0,1,1},ink); }
static int unissued(void)
{
    keyed=1;
    /* Nothing issued yet: neither rejection may invent a fence. */
    const struct step first[]={SEND(1,1,0,0,OS32_ERR_NOSYS),CHECK(GFX2_HOW_HW,0),
        SEND(1,1,0,0,OS32_ERR_NOSYS),TRANSFERS,{0}};
    next=first;
    return gfx2_draw_copy(other,(GXRect){1,0,2,1},screen,pair,&key) ||
           gfx2_draw_flush(borrow) || !complete() ? 8 : 0;
}

static int capacity(void)
{
    const struct step full[]={SEND(0,64,64,8,0),SEND(64,1,1,9,0),WAIT(9,0),PRESENT,PRESENT,{0}};
    keyed=0;
    next=full;
    u32 before=identities;
    for (int i=0; i<64; i++) if (fill(i)) return 2;
    /* One check in surface_live and one in enqueue, including on overflow. */
    if (next!=full || fill(64) || next!=full+1 || identities!=before+130 ||
        gfx2_draw_flush(owner) || gfx2_draw_flush(borrow) || identities!=before+132 ||
        gx_sync(borrow) || gfx2_draw_present(borrow,NULL) || gfx2_draw_present(owner,NULL) || !complete()) return 2;

    static u8 bytes[8192];
    u8 bits=0x81;
    for (u32 i=0; i<sizeof(bytes); i++) bytes[i]=i+1;
    const struct step split[]={SEND(0,1,1,9,0),SEND(8192,1,1,9,0),{0}};
    input=1;
    next=split;
    if (gfx2_draw_put(screen,(GXRect){0,0,8192,1},bytes,8192) || next!=split) return 3;
    memset(bytes,0,sizeof(bytes));
    if (gfx2_draw_mono(screen,(GXRect){8192,0,8,1},&bits,1,ink,NULL) || next!=split+1) return 3;
    bits=0;
    if (gfx2_draw_flush(borrow) || !complete()) return 3;
    input=0;
    return 0;
}

/* The first fill targets the display, the keyed COPY a borrowed CPU surface.
 * Commands 2 and 3 must return to the service together, or both be discarded. */
static int run(const struct step *steps,int prior,int rc)
{
    next=steps;
    src[0]=0;
    if (fill(0) || (prior && gfx2_draw_flush(owner)) ||
        gfx2_draw_copy(other,(GXRect){1,0,2,1},screen,pair,&key) || fill(2) || fill(3)) return 1;
    u32 before=identities;
    if (gfx2_draw_flush(borrow)!=rc || identities!=before+1) return 1;
    const struct step *sync=next;
    if (gfx2_draw_flush(owner) || next!=sync) return 1;
    return gx_sync(borrow) || gfx2_draw_present(borrow,NULL) || identities!=before+5 || !complete();
}

static int retries(void)
{
    keyed=1;
    const int errors[]={OS32_ERR_INVAL,OS32_ERR_IO,OS32_ERR_STALE,OS32_ERR_BUSY,OS32_ERR_NOSPC};
    for (unsigned i=0; i<3; i++) {
        const struct step stop[]={SEND(0,4,1,10,errors[i]),WAIT(10,0),PRESENT,{0}};
        if (run(stop,0,errors[i]) || pending) return 4;
    }
    const struct step band[]={SEND(0,4,1,11,OS32_ERR_NOSYS),WAIT(11,0),
        CHECK(GFX2_HOW_NOSUPPORT,0),TRANSFERS,SEND(2,2,2,12,0),WAIT(12,0),PRESENT,{0}};
    if (run(band,0,0)) return 5;
    const struct step sw[]={SEND(0,4,1,13,OS32_ERR_NOSYS),WAIT(13,0),CHECK(GFX2_HOW_SW,0),
        SEND(1,1,1,13,0),SEND(2,2,2,14,0),WAIT(14,0),PRESENT,{0}};
    /* The wait makes 5 visible. The adjacent key must leave its destination alone. */
    int lookup;
    struct gfx2_surf *target=gfx2_surf_get(other->desc.sid,app.owner,&lookup);
    if (!target || !target->kva) return 6;
    u8 *dst=target->kva;
    src[1]=3;
    dst[0]=dst[1]=dst[2]=9;
    real_sw=1;
    if (run(sw,0,0) || dst[0]!=9 || dst[1]!=5 || dst[2]!=9) return 6;
    real_sw=0;
    const struct step hw[]={SEND(0,1,1,15,0),SEND(1,3,0,15,OS32_ERR_NOSYS),WAIT(15,0),
        CHECK(GFX2_HOW_HW,0),SEND(1,1,1,16,0),SEND(2,2,0,0,OS32_ERR_STALE),
        WAIT(16,0),PRESENT,{0}};
    if (run(hw,1,OS32_ERR_STALE)) return 7;
    const struct step refused[]={SEND(0,4,1,17,OS32_ERR_NOSYS),WAIT(17,0),CHECK(GFX2_HOW_SW,0),
        SEND(1,1,0,17,OS32_ERR_NOSYS),WAIT(17,0),TRANSFERS,SEND(2,2,2,18,0),WAIT(18,0),PRESENT,{0}};
    if (run(refused,0,0)) return 8;
    const struct step failed[]={SEND(0,4,1,19,OS32_ERR_NOSYS),WAIT(19,OS32_ERR_STALE),
        WAIT(19,0),PRESENT,{0}};
    if (run(failed,0,OS32_ERR_STALE)) return 9;
    const struct step again[]={SEND(0,4,1,20,OS32_ERR_NOSYS),WAIT(20,0),CHECK(GFX2_HOW_HW,0),
        SEND(1,1,0,20,OS32_ERR_NOSYS),WAIT(20,OS32_ERR_IO),WAIT(20,0),PRESENT,{0}};
    if (run(again,0,OS32_ERR_IO)) return 9;
    for (unsigned i=0; i<sizeof(errors)/sizeof(*errors); i++) {
        const struct step check[]={SEND(0,4,1,21,OS32_ERR_NOSYS),WAIT(21,0),
            CHECK(0,errors[i]),PRESENT,{0}};
        const struct step single[]={SEND(0,4,1,22,OS32_ERR_NOSYS),WAIT(22,0),CHECK(GFX2_HOW_HW,0),
            SEND(1,1,0,22,errors[i]),WAIT(22,0),PRESENT,{0}};
        if (run(check,0,errors[i]) || run(single,0,errors[i])) return 10;
    }
    const struct step fail_t[]={SEND(0,4,1,23,OS32_ERR_NOSYS),WAIT(23,0),
        CHECK(GFX2_HOW_NOSUPPORT,0),BAND(OS32_ERR_NOSPC),PRESENT,{0}};
    if (run(fail_t,0,OS32_ERR_NOSPC)) return 11;
    return 0;
}

int probe(void)
{
    if (start_provider()) return 1;
    src_sid=alias(src,sizeof(src),1,GFX2_FMT_INDEX8,sizeof(src),GFX2_ROLE_DISPLAY);
    if (gfx2_draw_enter(0,&owner) || gfx2_draw_screen(owner,&screen) ||
        gfx2_draw_borrow_display(owner,&borrow) ||
        gfx2_draw_create(borrow,3,1,GFX2_FMT_INDEX8,GX_USAGE_CPU,&other)) return 1;
    int rc=unissued();
    if (!rc) rc=capacity();
    if (!rc) rc=retries();
    if (rc) return rc;
    static const struct step empty[]={{0}};
    next=empty;
    caller++;
    u32 before=identities;
    return gfx2_draw_flush(borrow)==OS32_ERR_STALE && identities==before+1 && !bad ? 0 : 12;
}
