#include "gfx2_sw.h"
#include "sys/dev/video/geforce/gf_v2.h"
#include "kstring.h"
int gfx2_draw_wait(struct gfx2_binding *b) { if (b->backing) __builtin_trap(); return 0; }
int gfx2_binding_get(struct gfx2_adapter *a, u32 h, struct gfx2_binding **out)
{ __builtin_trap(); }
void gfx2_dirty_mark(void *ctx, const struct gfx2_rect *r) { __builtin_trap(); }


int gfx2_session_info(u32 index, GFX2_SessionInfo *info)
{
    *info = (GFX2_SessionInfo){.colors = 256};
    return 0;
}
static u8 scratch[256];
void *kmalloc(u32 size) { return size <= sizeof(scratch) ? scratch : NULL; }
void kfree(void *p) { if (p != scratch) __builtin_trap(); }
int gfxsync_read_rows(GfxSyncCtx *ctx, u32 x, u32 y, u32 w, u32 h, u8 *dst, u32 pitch)
{ __builtin_trap(); }

static struct gf_v2 gf;
static struct gfx2_adapter adapter;
struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];
u32 gfx2_pal[256];
static int reject, packets, marks, kicks, stops;
static int emit(void *ctx, const struct gfx2_exec *ex, u32 f)
{
    if (reject && packets==1) return OS32_ERR_INVAL;
    packets++;
    return 0;
}
int gf2_fence_emit(struct gf2_chan *ch, struct gf2_fence *out, u32 dl)
{
    marks++;
    if (!reject && marks==2) return OS32_ERR_IO;
    *out=(struct gf2_fence){0};
    return 0;
}
int gf2_kick(struct gf2_chan *ch) { kicks++; return 0; }
int gf2_fence_wait(struct gf2_chan *ch, struct gf2_fence mark, u32 dl) { return 0; }
static int mark(void *ctx,u32 f,u32 dl) { return gf_v2_fence_emit(ctx,f,dl); }
static int kick(void *ctx) { return gf2_kick(gf.ch); }
static int stop(void *ctx) { stops++; return 0; }
static const GfxBackendV2 backend={.emit=emit,.fence_emit=mark,.kick=kick,.stop=stop};
struct gfx2_adapter *gfx2_adapter_get(u32 i) { return i ? 0 : &adapter; }
int gfx2_caller_get(struct gfx2_caller *c) { c->owner=2; return 0; }
struct gfx2_surf *gfx2_surf_get(u32 sid,u32 owner,int *rc)
{
    *rc=OS32_ERR_INVAL;
    return sid==1 && owner==2 ? &gfx2_surfs[0] : 0;
}
int gfx2_cpu_visible(const struct gfx2_surf *s) { return !!s->kva; }
int gfx2_check_exec(struct gfx2_adapter *a,const struct gfx2_exec *ex,u32 *how)
{
    *how=GFX2_HOW_HW;
    return 0;
}
int gfx2_surf_state_set(struct gfx2_surf *s,u32 st) { s->state=st; return 0; }
void gfx2_dirty_add(struct gfx2_surf *s,const struct gfx2_rect *r) {}
void gfx2_closing_sweep(struct gfx2_adapter *a) {}
void gfx_policy_reeval(void) {}
int gfx2_sync_get(const struct gfx2_adapter *a,u32 h,GfxSyncCtx **s,u32 *m) { return -1; }
int gfxsync_flush(GfxSyncCtx *s) { return 0; }
int gfx2_fmt_info(u32 f,struct gfx2_fmt_info *info) { info->cpp=1; return 0; }
/* This fixture only submits FILL to the hardware backend. */
u32 gfx2_px_read(const u8 *p, u32 fmt) { __builtin_trap(); }
int ring3_call_from_user(void) { return 0; }
int ring3_user_range_ok(u32 p,u32 n) { return 1; }
int ring3_user_range_writable(u32 p,u32 n) { return 1; }
const gfx2_sw_fn gfx2_sw_table[GFX2_OP_MAX+1]={0};
int gfx2_sw_ckey(const struct gfx2_exec *e,struct gfx2_rect *r) { return OS32_ERR_NOSYS; }
int gfx2_sw_rop(const struct gfx2_exec *e,struct gfx2_rect *r) { return OS32_ERR_NOSYS; }
int gfx2_sw_hostdata(const struct gfx2_exec *e, struct gfx2_rect *t) { __builtin_trap(); }
int gfx2_sw_readback(const struct gfx2_exec *e,u8 *out) { return OS32_ERR_NOSYS; }
void *kmemset(void *p,int c,u32 n)
{
    for (u32 i=0;i<n;i++) ((u8 *)p)[i]=c;
    return p;
}
void *kmemcpy(void *dst,const void *src,u32 n)
{
    for (u32 i=0;i<n;i++) ((u8 *)dst)[i]=((const u8 *)src)[i];
    return dst;
}
static int trial(int healthy)
{
    reject=healthy;
    packets=marks=kicks=stops=0;
    gf=(struct gf_v2){0};
    adapter=(struct gfx2_adapter){.be=&backend,.ctx=&gf,.flags=GFX2_AF_ACTIVE,.gen=7,
                                  .fence={.issued=20,.completed=20}};
    gfx2_surfs[0]=(struct gfx2_surf){.sid=1,.fmt=GFX2_FMT_INDEX8,.w=2,.h=2,.state=GFX2_ST_IDLE};
    GFX2_Op fill={.op=GFX2_OP_FILL,.dst=1,.dw=1,.dh=1,.rop=GFX2_ROP_PATCOPY};
    GFX2_Op batch[]={fill,fill};
    u32 done=99, fence=99;
    int rc=gfx2_submit(0,batch,2,7,&done,&fence);
    if (done!=1 || adapter.fence.reserved || gf.ring.count!=1 || gf.ring.e[0].v2!=21) return 1;
    if (healthy)
        return rc==OS32_ERR_INVAL && fence==21 && marks==1 && packets==1 &&
            kicks==1 && !stops && !adapter.fence.failed_upto ? 0 : 36;
    if (rc!=OS32_ERR_IO || marks!=2 || packets!=2 || stops!=1 || kicks) return 4;
    if (adapter.fence.failed_after!=20 || adapter.fence.failed_upto!=22 ||
        gfx2_surfs[0].last_write!=22 || gfx2_surfs[0].state!=GFX2_ST_LOST ||
        gfx2_fence_wait(0,22,1)!=OS32_ERR_STALE) return 2;
    if (fence==22) return 0;
    if (fence!=21) return 3;
    static const char msg[]="XFAIL S-F-5: failed mark 22 recorded, public submit returns prefix 21\n";
    __asm__ volatile("int $0x80" :: "a"(4),"b"(1),"c"(msg),"d"(sizeof(msg)-1) : "memory");
    return 0;
}
void _start(void)
{
    int rc=trial(0);
    if (!rc) rc=trial(1);
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}

/* These 80-byte submissions never run a 359 pixel operation. */
int gfx2_run_masked(const struct gfx2_exec *e, struct gfx2_rect *t) { __builtin_trap(); }
int gfx2_run_composite(const struct gfx2_ext_exec *r, struct gfx2_rect *t) { __builtin_trap(); }

struct gfx2_surf *gfx2_find_alias(u32 a, u32 h, u32 role) { return NULL; }
struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n) { __builtin_trap(); }

struct layer_candidate;
void cursor_blend(struct layer_head *h, const struct layer_candidate *c, int x, int y, u32 n, u8 *p)
{ __builtin_trap(); }
