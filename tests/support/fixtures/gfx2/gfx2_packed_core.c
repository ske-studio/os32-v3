#include "layer_private.h"
#include "sys/platform/pc98/video/pc98_kind.h"
#define GFX2_PACKED_CORE
#define _start session_probe
#include "gfx2_session_switch.c"
#undef _start
#include "session.h"
#include "gfx2_sw.h"
unsigned packed_frees;
int stop_results[8];
static u32 head_mode[2] = {1, 0};
enum { DRAW_PITCH = TEST == 47 ? 16388 : 640, DRAW_BYTES = TEST == 47 ? 2*16388 : 5*PAGE_SIZE };
static u8 front[2][DRAW_BYTES];
enum event { MODE0, MODE1, PALETTE, BIND, WRITE, PRESENT };
static enum event events[16];
static unsigned nevents, tracking, palette_rc, present_rc;
static u32 last_mode[2];
static struct gfx2_rect last_rect;
static void record(enum event e)
{
    if (!tracking) return;
    check(nevents < 16 && !appslot_gui_present_ok(),"closed grant during restore");
    events[nevents++]=e;
}
static unsigned row_calls, row_writes, single_writes, present_calls;
static struct gfx2_rect shown[5];
static unsigned bind_count,release_count,set_count,pal_count,last_present;
static int bind_rc,set_rc;
static void *last_release;
static unsigned release_stops;
static unsigned char pixels[8][DRAW_BYTES];
static unsigned ctx_head[8];
static int hinfo(void *ctx,u32 h,GFX2_HeadInfo *out)
{
    *out=(GFX2_HeadInfo){.attached=!!head_mode[h],.mode_id=head_mode[h],.connector_mask=1};
    return 0;
}
static int minfo(void *ctx,u32 h,u32 fmt,u32 i,GFX2_ModeInfo *out)
{
    if ((TEST==24 || TEST==49) && !h && fmt==GFX2_FMT_XRGB8888 && !i) {
        *out=(GFX2_ModeInfo){.id=3,.fmt=fmt,.w=160,.h=32}; return 0;
    }
    if (fmt!=GFX2_FMT_INDEX8 || i>=2) return OS32_ERR_INVAL;
    *out=(GFX2_ModeInfo){.id=i+1,.fmt=fmt,.w=DRAW_PITCH,.h=TEST==47 ? 2 : 32}; return 0;
}
static int cinfo(void *ctx,u32 i,GFX2_ConnectorInfo *out)
{ *out=(GFX2_ConnectorInfo){.possible_heads=3}; return 0; }
static int mset(void *ctx,u32 h,u32 mask,const GFX2_ModeInfo *m,const struct gfx2_surf *s)
{ set_count++; last_mode[h]=m->id; record(h?MODE1:MODE0); if (!set_rc) head_mode[h]=m->id; return set_rc; }
static int colors(void *ctx,u32 first,u32 n,const u32 *rgb)
{ check(first==0 && n==256 && rgb[239]==0x197bce,"restore color"); pal_count++; record(PALETTE); return palette_rc; }
static u32 restored_palette[256];
static unsigned restored_count;

static int capture_colors(void *ctx, u32 first, u32 count, const u32 *rgb)
{
    if (count == 256 && first == 0) {
        if (TEST == 49)
            check(!gfx2_palette_get(0, 0, 0, NULL), "TrueColor palette size during restore");
        kmemcpy(restored_palette, rgb, sizeof(restored_palette));
        restored_count++;
    } else {
        check(first == 20 && count == 1, "single palette update");
    }
    return 0;
}

static void parent_colors(u32 display_sid)
{
    const u32 parent = 0x197bce, child = 0;
    u32 saved[256], value, draw_sid;
    provider.fixed_scan = true;
    provider.scan_pool = 0;
    provider.apply_palette = capture_colors;
    check(!gfx2_palette(0, 20, 1, &parent), "set parent color");
    check(!gfx2_palette_get(0, 0, 256, saved), "read parent palette");
    if (TEST == 49) {
        check(!gfx2_mode_set(0, 0, 1, 3, display_sid), "TrueColor parent mode");

        check(!gfx2_palette_get(0, 0, 0, NULL), "TrueColor palette size");
    }
    check(!gfx2_screen_surface(0, 0, GFX2_ROLE_DRAW, &draw_sid), "parent DRAW");
    check(!enter_child(), "child enter");
    if (TEST == 48) {
        check(!gfx2_palette(0, 20, 1, &child), "change child color");
    }
    check(!gfx2_display_leave(0), "child leave");
    check(!restored_count, "no early palette restore");
    check(gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) == 1, "resume parent");
    check(restored_count == 1 && !memcmp(saved, restored_palette, sizeof(saved)),
          "provider receives saved palette");
    if (TEST == 48)
        check(!gfx2_palette_get(0, 20, 1, &value) && value == parent, "INDEX8 parent GET");
}

static int bscreen(void *ctx,u32 h,const GFX2_ModeInfo *m,struct native_screen *out)
{
    record(BIND);
    unsigned i=bind_count++;
    check(i<8,"context slots");
    ctx_head[i]=h;
    kmemset(pixels[i],0,sizeof(pixels[i]));
    *out=(struct native_screen){.display_fmt=m->fmt,.transfer_fmt=m->fmt,.ctx=&ctx_head[i],
        .draw={.fmt=m->fmt,.w=m->w,.h=m->h,.pitch=DRAW_PITCH,.bytes=DRAW_BYTES,.pool=GFX2_POOL_SYSMEM,.kva=pixels[i]}};
    return bind_rc;
}
static int rows(void *ctx,u32 write,const struct gfx2_rect *r,u8 *p,u32 pitch)
{
    u8 *data=pixels[(unsigned *)ctx-ctx_head];
    if (write) {
        record(WRITE); row_writes++;
        if (r->w==1 && r->h==1) single_writes++;
    }
    row_calls++;
    data += r->y*DRAW_PITCH+r->x;
    for (int y=0;y<r->h;y++) {
        if (TEST == 52 && write && r->x == 4 && y == 1) return OS32_ERR_IO;
        if (write) kmemcpy(data+y*DRAW_PITCH,p+y*pitch,r->w);
        else kmemcpy(p+y*pitch,data+y*DRAW_PITCH,r->w);
    }
    return 0;
}
static int show(void *ctx,const struct gfx2_rect *r) {
    if (present_calls < sizeof(shown)/sizeof(shown[0])) shown[present_calls] = *r;
    present_calls++;
    record(PRESENT);
    last_rect=*r;
    if (present_rc) return present_rc;
    u32 head=*(u32 *)ctx;
    last_present=head+1;
    u8 *data=pixels[(unsigned *)ctx-ctx_head];
    for (int y=r->y;y<r->y+r->h;y++)
        kmemcpy(front[head]+DRAW_PITCH*y+r->x,data+DRAW_PITCH*y+r->x,r->w);
    return 0;
}
static int raw_present(int x,int y,int w,int h)
{
    for (int row=y;row<y+h;row++)
        kmemcpy(front[0]+row*DRAW_PITCH+x,draw+row*mode.pitch+x,w);
    return 0;
}
static void raw_fill(u8 color)
{
    for (int y=0;y<8;y++) kmemset(draw+y*mode.pitch,color,16);
    DISPLAY_FALLBACK_BACKEND->present_rect=raw_present;
    gfx_present_rect(0,0,16,8);
}
static void release(void *ctx) { release_count++; last_release=ctx; release_stops=stop_calls; }
static int native_enum(void *ctx,u32 h,u32 fmt,u32 i,GFX2_ModeInfo *out) {return OS32_ERR_INVAL;}
static int check_native(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    *how = GFX2_HOW_NOSUPPORT;
    return 0;
}
static int run_native(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed)
{ __builtin_trap(); }
static unsigned row_outputs;
static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    ++row_outputs;
    if ((TEST == 50 || TEST == 51 || TEST == 53) && y == 2) return OS32_ERR_IO;
    kmemcpy(front[*(u32 *)ctx] + y * DRAW_PITCH + x, in, n);
    return 0;
}

static struct native_ops ops={.check_native=check_native,.run_native=run_native,.native_mode=native_enum,.bind_screen=bscreen,.present=show, .front_row=front_row,.rows=rows};
int direct;
static u32 retirement;
static int flip_req(void *ctx,u32 h,const struct gfx2_surf *s,u32 fl,u32 dl){return OS32_ERR_AGAIN;}
static int flip_done(void *ctx,u32 h,u32 *done){*done=retirement;return 0;}
u32 paging_pte_flags(u32 va) {return 0;}
int paging_gfx2_map(struct addrspace *space,u32 va,u32 pa,u32 n,u32 flags) {return 0;}
int gfx2_gart_pfns(const struct gfx2_surf *s,const u32 **p,u32 *n) {__builtin_trap();}
int gfxsync_read_rows(GfxSyncCtx *ctx,u32 x,u32 y,u32 w,u32 h,u8 *dst,u32 pitch) {return 0;}
int gfxsync_write_rows(GfxSyncCtx *ctx,u32 x,u32 y,u32 w,u32 h,const u8 *src,u32 pitch) {return 0;}
static unsigned live_aliases(void)
{
    unsigned count=0;
    for (unsigned i=0;i<GFX2_MAX_SURFACES;i++)
        if (gfx2_surfs[i].role && (gfx2_surfs[i].flags & GFX2_SF_ALIAS)) count++;
    return count;
}

static int uniform(const u8 *bytes,u32 length,u8 value)
{
    for (u32 i=0;i<length;i++) if (bytes[i]!=value) return 0;
    return 1;
}

static int same_desc(const GFX2_SurfaceDesc *a,const GFX2_SurfaceDesc *b)
{
    return a->sid==b->sid && a->gen==b->gen && a->w==b->w && a->h==b->h &&
           a->fmt==b->fmt && a->pool==b->pool && a->usage==b->usage && a->tiling==b->tiling &&
           a->pitch==b->pitch && a->bytes==b->bytes && a->gpu_off==b->gpu_off && a->state==b->state;
}

static struct { GFX2_Op op; u32 done, fence, how; } user_ok;
static u8 user_bad[4];
int ring3_user_range_ok(u32 p, u32 n)
{
    if (!ring3_call_from_user()) return 1;
    return p >= (u32)&user_ok && n <= sizeof(user_ok) && p-(u32)&user_ok <= sizeof(user_ok)-n;
}
int ring3_user_range_writable(u32 p,u32 n) { return ring3_user_range_ok(p,n); }
static void check_fault_entries(u32 sid,u32 old,u32 current)
{
    ring3_in_syscall=1;
    check(!ring3_user_range_ok((u32)user_bad,sizeof(user_bad)),"user range");
    user_ok.op=(GFX2_Op){.op=GFX2_OP_FILL,.dst=sid,.dw=1,.dh=1,.rop=0};
    for (u32 i=0;i<2;i++) {
        u32 gen=i ? current : old;
        check(gfx2_submit(0,&user_ok.op,1,gen,&user_ok.done,&user_ok.fence)==OS32_ERR_STALE,"stale submit");
        /* Direct HAL entry. User buffers are valid. The KAPI wrapper owns range validation. */
        check(gfx2_check_actual(0,gen,&user_ok.op,&user_ok.how)==(i ? OS32_ERR_IO : OS32_ERR_STALE),"fault query");
    }
}
static int issue(GFX2_Op *op, u32 gen)
{
    u32 done, fence;
    int rc = gfx2_submit(0, op, 1, gen, &done, &fence);
    if (!rc) check(done == 1, "completed command");
    return rc;
}

static void packed_commands(u32 draw, struct gfx2_surf *s, u32 gen)
{
    u8 image[128], result[128];
    for (unsigned i = 0; i < sizeof(image); i++) image[i] = 100 + i;
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA,.dst=draw,.dw=16,.dh=8,.pitch=16,.data=(u32)image};
    GFX2_Op get = {.op=GFX2_OP_READBACK,.src=draw,.sw=16,.sh=8,.pitch=16,.data=(u32)result};
    GFX2_Op fill = {.op=GFX2_OP_FILL,.dst=draw,.rop=GFX2_ROP_PATCOPY,.dw=1,.dh=1,.fg={15,0}};
    if (TEST == 40) {
        u8 values[] = {0,15,16,255};
        kmemcpy(image, values, sizeof(values));
        check(!issue(&put, gen) && !issue(&get, gen) && !memcmp(result, image, sizeof(image)), "packed PUT GET");
        return;
    }
    if (TEST == 41) {
        s->kva = pixels[7]; s->pitch = 640;
        s->kva[0] = 16; s->kva[1] = 255;
        check(!gfx2_bind_window(1,0,gen,s->sid,s->gen,s->w,s->h) &&
              !gfx2_copy_window(1,(GXRect){0,0,2,1},0,0) && !issue(&get,gen) &&
              result[0]==16 && result[1]==255,"packed window");
        return;
    }
    if (TEST == 47) {
        static u8 wide[16388*2];
        u32 how;
        get.sw=16388; get.sh=2; get.pitch=16388; get.data=(u32)wide;
        fill.dw=16384;
        check(!gfx2_check_actual(0,gen,&fill,&how) && how==GFX2_HOW_SW &&
              !issue(&fill,gen) && !issue(&get,gen),"width 16384");
        for (unsigned i=0;i<sizeof(wide);i++)
            check(wide[i]==(i<16384 ? 15 : 0),"width boundary pixels");
        fill.dw++; fill.fg.v=11;
        unsigned writes=row_writes;
        check(!gfx2_check_actual(0,gen,&fill,&how) && how==GFX2_HOW_SW &&
              !issue(&fill,gen) && row_writes==writes+3 && !issue(&get,gen),"width 16385");
        for (unsigned i=0;i<sizeof(wide);i++)
            check(wide[i]==(i<16385 ? 11 : 0),"split width pixels");
        return;
    }
    if (TEST==43) image[2*16+6]=9;
    if (TEST==44) {
        const u8 keys[] = {5,6,7,8,9};
        kmemcpy(image, keys, sizeof(keys));
    }
    if (TEST==45) image[1*16+2]=image[2*16+3]=7;
    check(!issue(&put,gen) && !gfx2_present_draw(0,0,0,0,640,32),"initial image");
    if (TEST==46) {
        fill.rop=0x55;
        image[0]^=255;
        check(!issue(&fill,gen) && !issue(&get,gen) &&
              !memcmp(image,result,sizeof(image)),"invert FILL");
        return;
    }
    if (TEST==45) {
        GFX2_Op copy={.op=GFX2_OP_COPY,.dst=draw,.src=draw,.rop=GFX2_ROP_SRCCOPY,
            .flags=GFX2_F_SRCKEY,.skey={7,7},.sx=1,.sy=1,.dx=2,.dy=2,.sw=5,.dw=5,.sh=4,.dh=4};
        check(!issue(&copy,gen) && !issue(&get,gen),"overlap COPY");
        for (unsigned y=0;y<8;y++) for (unsigned x=0;x<16;x++) {
            u8 value=image[y*16+x];
            if (x>=2 && x<7 && y>=2 && y<6 && image[(y-1)*16+x-1]!=7)
                value=image[(y-1)*16+x-1];
            check(result[y*16+x]==value,"overlap pixels");
        }
        return;
    }
    u8 bits[]={0xa0,0x50};
    GFX2_Op op={.op=GFX2_OP_MONO,.dst=draw,.dx=2,.dy=1,.dw=8,.dh=2,
        .fg={200,0},.bg={0,GFX2_CX_TRANSPARENT},.pitch=1,.data=(u32)bits};
    static u8 source[3*7]={7,9,7,9,0,0,0, 9,7,7,9,0,0,0, 7,7,7,7};
    if (TEST==43) {
        s->kva=source; s->pitch=7; s->w=4; s->h=3;
        op=(GFX2_Op){.op=GFX2_OP_COPY,.dst=draw,.src=s->sid,.rop=GFX2_ROP_SRCCOPY,
            .flags=GFX2_F_SRCKEY,.skey={7,7},.dx=5,.dy=2,.sw=4,.dw=4,.sh=3,.dh=3};
    }
    if (TEST==44) bits[0]=bits[1]=0;
    unsigned calls=row_calls, writes=row_writes;
    check(!issue(&op,gen),"sparse command");
    present_calls=0;
    if (TEST==44) {
        check(row_calls==calls && !gfx2_present_draw(0,0,0,0,640,32) && !present_calls,"transparent MONO");

        /* GFX_LIB2_D3_DESIGN.md §5 C (INDEX8 DRAW): preserve a dirty hole
           and leave the outside marker pending until the next present. */
        raw_fill(0xa7);
        fill.dy=1; fill.dx=4;
        check(!issue(&fill,gen),"old dirty hole");
        fill.dx=14;
        check(!issue(&fill,gen),"outside marker");
        check(!issue(&op,gen),"transparent over old dirty");
        op.dh=1; op.dx=1; bits[0]=0x82;
        GFX2_Op copy={.op=GFX2_OP_COPY,.dst=draw,.src=draw,.rop=GFX2_ROP_SRCCOPY,
            .flags=GFX2_F_SRCKEY,.skey={6,8},.dx=9,.dy=1,.sw=5,.dw=5,.sh=1,.dh=1};
        check(!issue(&op,gen) && !issue(&copy,gen),"same row MONO and keyed COPY");
        const u8 expected[]={0xa7,200,0xa7,0xa7,15,0xa7,0xa7,200,0xa7,5,0xa7,0xa7,0xa7,9,0xa7,0xa7};
        check(!gfx2_present_draw(0,0,0,1,14,1) && present_calls==5 &&
              !memcmp(front[0]+DRAW_PITCH,expected,16),"old dirty and clean holes");
        const int positions[]={1,4,7,9,13};
        for (unsigned i=0; i<5; ++i)
            check(shown[i].x==positions[i] && shown[i].y==1 &&
                  shown[i].w==1 && shown[i].h==1,"same row present intervals");
        present_calls=0;
        check(!gfx2_present_draw(0,0,0,0,640,32) && present_calls==1 &&
              shown[0].x==14 && shown[0].y==1 && shown[0].w==1 && shown[0].h==1 &&
              front[0][DRAW_PITCH+14]==15,"remaining outside marker");
        return;
    }
    check(row_writes==writes+4 && single_writes==4,"four sparse writes");
    const u8 raw_color=0xa7;
    const int probe=2*16+6;
    if (TEST==43) check(front[0][2*DRAW_PITCH+6]==9,"same-color COPY front before raw");
    raw_fill(raw_color);
    for (int y=0;y<8;y++)
        check(uniform(front[0]+y*DRAW_PITCH,16,raw_color),"raw front");
    check(!issue(&get,gen) && result[probe]==image[probe],"raw preserves DRAW at (6,2)");

    u8 expected_front[128];
    kmemset(expected_front,raw_color,sizeof(expected_front));
    const int mono_points[]={18,35,20,37}, key_points[]={38,53,40,56};
    const int *points=TEST==43 ? key_points : mono_points;
    for (int part=0;part<2;part++) {
        present_calls=0;
        int rc=part ? gfx2_present_draw(0,0,0,0,640,32) :
                      gfx2_present_draw(0,0,op.dx,op.dy,2,2);
        check(!rc,"sparse present succeeds");
        for (int i=0;i<2;i++) {
            int point=points[part*2+i];
            expected_front[point]=image[point]=TEST==43 ? 9 : 200;
        }
        for (int y=0;y<8;y++)
            check(!memcmp(front[0]+y*DRAW_PITCH,expected_front+y*16,16),
                  part ? "remaining sparse front" : "partial sparse front");
        check(present_calls==2,"partial and remaining presents");
        for (int i=0;i<2;i++) {
            int point=points[part*2+i];
            check(shown[i].w==1 && shown[i].h==1 && shown[i].x==point%16 &&
                  shown[i].y==point/16,"sparse present rectangles");
        }
    }
    present_calls=0;
    check(!gfx2_present_draw(0,0,0,0,640,32) && !present_calls &&
          !issue(&get,gen) && !memcmp(result,image,sizeof(image)),"clean present and GET");
}

void _start(void)
{
    u32 d=0xabcdef,raw,unused;
    kmemset(front, 0x95, sizeof(front));
    v2.enum_mode=minfo;v2.enum_head=hinfo;v2.enum_conn=cinfo;v2.mode_set=mset;v2.palette=colors;
    DISPLAY_FALLBACK_BACKEND->native_ops=&ops;
    DISPLAY_FALLBACK_BACKEND->native_release=release;
    if (TEST == 50 || TEST == 51) direct = 2;
    setup(5*PAGE_SIZE);
    struct gfx2_adapter *a=&gfx2_adapters[0];
    check(!bind_count,"enter bound");
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&raw),"raw display");
    if (TEST == 48 || TEST == 49) { parent_colors(raw); passed(); }
    struct gfx2_surf *s=&gfx2_surfs[50];
    *s=(struct gfx2_surf){.sid=50,.owner=owner,.state=GFX2_ST_IDLE,.fmt=1,.w=640,.h=32,
        .pool=GFX2_POOL_SYSMEM,.usage=GFX2_USE_SCANOUT};
    if (TEST==14) {
        unsigned stops = stop_calls;
        provider.stop_before_detach = 1;
        gui=0; switch_active=1; stop_results[stop_calls]=OS32_ERR_IO;
        check(!gfx2_display_leave(0) && stop_calls == stops + 1 && a->state==GFX2_AD_LOST_HELD &&
              gfx2_active()==&gfx2_adapters[1] && !release_count,"raw leave after failed stop");
        passed();
    }
    GFX2_ModeInfo end;
    check(gfx2_mode_get(0,0,1,2,&end)==OS32_ERR_INVAL,"mode enumeration end");
    if (TEST==8) {
        v2.flip=flip_req; v2.flip_done=flip_done;
        check(!gfx2_mode_set(0,0,1,2,s->sid),"select scan");
        check(gfx2_flip(0,0,s->sid,0,1)==OS32_ERR_AGAIN,"queue flip");
        check(gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&d)==OS32_ERR_BUSY && !bind_count,"pending flip");
        retirement=s->sid;
        check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&d) && bind_count==1,"retired flip");
        passed();
    }
    if (TEST==9 || TEST==10 || TEST==38) {
        provider.scan_pool=0; direct=1; as.generation=1;
        if (TEST==38) {
            check(!gfx2_mode_set(0,0,1,2,raw) && set_count==1,"fixed raw ready");
            passed();
        }
        void *va;u32 pitch,sid;
        check(!gfx2_screen_surface(0,0,TEST==9?GFX2_ROLE_CLIENT:GFX2_ROLE_DISPLAY,&sid),"alias");
        check(!gfx2_lock(sid,GFX2_LOCK_READONLY,&va,&pitch),"lock fixed");
        check(gfx2_mode_set(0,0,1,2,raw)==OS32_ERR_BUSY && !set_count,"fixed busy");
        unmap_rc=OS32_ERR_IO;
        check(gfx2_unlock(sid)==OS32_ERR_IO,"unmap fixed");
        check(gfx2_mode_set(0,0,1,2,raw)==(TEST==9?OS32_ERR_IO:OS32_ERR_STALE) && !set_count,"fixed keep");
        if(TEST==10) check(gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&unused)==OS32_ERR_INVAL,"fixed reacquire");
        check(devres_current() && stop_display()==OS32_ERR_IO && !devres_current(),"failed retirement releases key");
        passed();
    }
    if (TEST==1) {
        unsigned slots=live_aliases(), frees=packed_frees;
        bind_rc=OS32_ERR_NOSPC;
        check(gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&d)==bind_rc && !a->head[0].binding.alias && d==0xabcdef && !release_count && !last_present && !set_count,"failed bind");
        GFX2_SurfaceDesc desc;
        check(!gfx2_surface_desc(raw,&desc) && live_aliases()==slots && packed_frees==frees+1,"failed bind returns slots");
        bind_rc=0;
    }
    u32 head=TEST==2 || TEST==4 || TEST==13 || TEST==15 || TEST==17;
    u32 head0_draw=0,client=0;
    if (TEST==2) {
        check(!gfx2_screen_surface(0,0,GFX2_ROLE_CLIENT,&client),"head zero CLIENT");
    }
    if (head) {
        check(gfx2_screen_surface(0,1,GFX2_ROLE_DRAW,&unused)==OS32_ERR_NOSYS && !bind_count,"unconfigured head");
        check(!gfx2_mode_set(0,1,1,2,s->sid),"configure head 1");
    }
    struct gfx2_surf *old_scan=&gfx2_surfs[51];
    if (TEST>=28 && TEST<=31) {
        *old_scan=*s;
        old_scan->sid=51;
        check(!gfx2_mode_set(0,0,1,1,old_scan->sid) &&
              a->head[0].scan_sid==old_scan->sid && old_scan->scan_ref==1,"old scan ready");
    }
    check(!gfx2_screen_surface(0,head,GFX2_ROLE_DRAW,&d),"packed bind");
    if (TEST==2) {
        check(bind_count==1 && !gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&head0_draw),"head zero DRAW");
    }
    if (TEST >= 50 && TEST <= 53) {
        struct gfx2_binding *b = &a->head[0].binding;
        struct layer_head *h = b->layers;
        u8 *base = P2V(h->base.pfn << 12);
        if (TEST <= 51) {
            struct gfx2_surf *display = gfx2_find_alias(0, 0, GFX2_ROLE_DISPLAY);
            display->dirty = (struct gfx2_rect){1,1,4,3};
            kmemset(display->kva + display->pitch + 1, 73, 4);
            kmemset(pixels[0] + DRAW_PITCH + 1, 91, 4);
            gfx2_dirty_mark(b, &display->dirty);
            int w = TEST == 50 ? 4 : 3;
            check(gfx2_present(0,0,1,1,w,3) == OS32_ERR_IO && a->state == GFX2_AD_LOST &&
                  row_outputs == 2 && display->dirty.y == (w == 4 ? 2 : 1) &&
                  display->dirty.h == (w == 4 ? 2 : 3) && b->dirty[80] == 0x78 &&
                  uniform(base+641,w,73) && uniform(front[0]+641,w,73) &&
                  !base[1281] && front[0][1281] == 0x95, "raw prefix");
        } else {
            s->kva = pixels[7];
            s->pitch = 640;
            kmemset(s->kva, 37, 3*640);
            check(!gfx2_bind_window(1,0,a->gen,s->sid,s->gen,s->w,s->h) &&
                  !gfx2_copy_window(1,(GXRect){0,0,2,1},1,1) &&
                  !gfx2_present_draw(0,0,1,1,2,1), "first fragment");
            h->current[1] = (struct layer_candidate){.visible=1,.how=GFX2_HOW_SW,
                .box={4,1,1,3},.x=4,.y=1,.w=1,.h=3,.cursor={.pfn=V2P(bases[3])/PAGE_SIZE,.n=1}};
            int rc = gfx2_copy_window(1,(GXRect){0,0,2,3},4,1);
            if (!rc) rc = gfx2_present_draw(0,0,4,1,2,3);
            check(rc == OS32_ERR_IO && a->state == GFX2_AD_LOST && present_calls == 1 &&
                  row_outputs == (TEST == 52 ? 0 : 2) && base[641] == 37 && front[0][641] == 37 &&
                  base[644] == (TEST == 52 ? 0 : 37) && front[0][644] == (TEST == 52 ? 0x95 : 37) &&
                  !base[1284] && front[0][1284] == 0x95, "fragment completion");
        }
        passed();
    }
    if (TEST>=40 && TEST!=54) { packed_commands(d,s,a->gen); passed(); }
    if (TEST>=32 && TEST<=35) {
        const int rejects[]={OS32_ERR_INVAL,OS32_ERR_NOSYS,OS32_ERR_BUSY,OS32_ERR_NOSPC};
        u32 gen=a->gen;
        set_rc=rejects[TEST-32];
        check(gfx2_mode_set(0,0,1,2,s->sid)==set_rc && a->gen==gen && a->state==GFX2_AD_OK &&
              !stop_calls && a->head[0].binding.alias->sid==d,"mode rejection");
    } else if (TEST==39) {
        gui=0;
        unsigned frees=packed_frees;
        GFX2_SurfaceDesc desc;
        check(!gfx2_display_leave(0) && release_count==1 && packed_frees==frees+1 &&
              gfx2_surface_desc(d,&desc)==OS32_ERR_STALE,"CUI head zero release");
    } else if (TEST>=28 && TEST<=31) {
        unsigned gen=a->gen, stops=stop_calls;
        unsigned old_refs=old_scan->scan_ref;
        void *old=a->head[0].binding.screen.ctx;
        if (TEST>=30) a->state=GFX2_AD_LOST_HELD;
        else a->state=GFX2_AD_LOST;
        stop_results[stops+(TEST>=30)]=(TEST%2)?OS32_ERR_IO:0;
        set_rc=OS32_ERR_IO;
        int rc=gfx2_mode_set(0,0,1,2,s->sid);
        check(a->head[0].scan_sid==old_scan->sid && old_scan->scan_ref==old_refs &&
              !s->scan_ref,"recovery preserves old scan and references");
        check(rc==OS32_ERR_IO && a->gen==gen &&
              stop_calls==stops+1+(TEST>=30) && release_count==1 && last_release!=old &&
              release_stops==stop_calls && a->state==((TEST%2)?GFX2_AD_LOST_HELD:GFX2_AD_LOST),
              "recovery stop and context");
        gui=0;
        check(gfx2_display_leave(0)==((TEST%2)?OS32_ERR_IO:0) &&
              release_count==((TEST%2)?1:2),"leave after recovery");
    } else if (TEST==11) {
        provider.scan_pool=0;
        struct gfx2_binding *b=&a->head[0].binding;
        gfx2_dirty_mark(b,&(struct gfx2_rect){3,0,1,1});
        unsigned binds=bind_count, issues=set_count;
        check(!gfx2_mode_set(0,0,1,1,raw) && d==b->alias->sid && b->dirty[0]==0x10 &&
              !gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&unused) && unused==raw &&
              binds==bind_count && issues==set_count,"unchanged fixed binding");
    } else if (TEST==12 || TEST==13 || TEST==15 || TEST==16 || TEST==17) {
        gui=0;
        int fail=TEST==12 || TEST==13;
        unsigned frees=packed_frees;
        unsigned stops = stop_calls;
        if (fail) {
            provider.stop_before_detach = 1;
            switch_active=1;
            stop_results[stop_calls]=OS32_ERR_IO;
        }
        u32 id,gen;
        if (TEST>=16) {
            check(!gfx2_display_enter(0,&id,&gen) && stop_calls==stops && !release_count &&
                  packed_frees==frees && a->head[head].binding.alias->sid==d,
                  "same mode keeps DRAW");
            appslot_gfx_access(0);
        }
        int rc=TEST==15 ? stop_display() : TEST>=16 ? gfx2_display_enter(0,&id,&gen) : gfx2_display_leave(0);
        check((!fail || stop_calls == stops + 1) && rc==(fail?OS32_ERR_IO:0) && release_count==!fail && packed_frees==frees+1,
              "CUI release counts");
        GFX2_SurfaceDesc desc;
        check(gfx2_surface_desc(d,&desc)==OS32_ERR_STALE && !a->head[head].binding.alias &&
              (!fail || (a->state==GFX2_AD_LOST_HELD && gfx2_active()==&gfx2_adapters[1])),
              "CUI old adapter and DRAW");
    } else if (TEST==18) {
        void *va; u32 pitch;
        struct gfx2_surf *alias=a->head[0].binding.alias;
        const u32 flags[]={GFX2_LOCK_READONLY,0,GFX2_LOCK_DISCARD};
        for(unsigned i=0;i<3;i++)
            check(gfx2_lock(d,flags[i],&va,&pitch)==OS32_ERR_NOSYS && alias->state==GFX2_ST_IDLE &&
                  !alias->map_as,"DRAW lock");
    } else if (TEST==1 || TEST==2) {
        check(!head || gfx2_screen_surface(0,1,GFX2_ROLE_DISPLAY,&unused)==OS32_ERR_INVAL,"head 1 raw");
        if (head) {
            GFX2_HeadInfo info;
            check(gfx2_screen_surface(0,1,GFX2_ROLE_CLIENT,&unused)==OS32_ERR_INVAL &&
                  gfx2_present(0,1,0,0,1,1)==OS32_ERR_INVAL &&
                  !gfx2_head_info(0,1,&info) && info.scanout_sid==s->sid &&
                  !gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&unused) && unused==raw &&
                  !gfx2_screen_surface(0,0,GFX2_ROLE_CLIENT,&unused) && unused==client,"head one scan");
        }
        struct gfx2_rect pixel={0,0,1,1};
        struct gfx2_binding *b=&a->head[head].binding;
        check(!row_calls && !last_present && b->generation==a->gen && b->alias->sid==d && b->alias->head==head &&
              !b->alias->adapter && b->alias->role==GFX2_ROLE_DRAW && uniform(b->dirty,80*32,0),"fresh binding");
        for (u32 i=0;i<sizeof(front[head]);i++)
            check(!b->screen.draw.kva[i] && front[head][i]==0x95,"initial pixels");
        u8 value=0x71;
        check(!rows(b->screen.ctx,1,&pixel,&value,1),"write pixel");
        gfx2_dirty_mark(b,&pixel);
        check(!gfx2_present_draw(0,head,0,0,1,1) && last_present==head+1,"present ctx");
        if (head) {
            struct gfx2_binding *zero=&a->head[0].binding;
            check(zero->alias->sid==head0_draw && !zero->dirty[0] && !zero->screen.draw.kva[0] &&
                  front[0][0]==0x95,"independent head zero");
        }
        check(last_rect.x==0 && last_rect.y==0 && last_rect.w==1 && last_rect.h==1 && present_calls==1 &&
              front[head][0]==value && uniform(b->dirty,80*32,0),"presented pixel");
        for (u32 i=1;i<sizeof(front[head]);i++) check(front[head][i]==0x95,"front outside damage");
    } else if (TEST==3) {
        direct=1; as.generation=1;
        void *va;u32 pitch;
        check(!gfx2_lock(raw,GFX2_LOCK_READONLY,&va,&pitch),"raw lock");
        check(gfx2_mode_set(0,0,1,2,s->sid)==OS32_ERR_BUSY && !set_count,"locked raw scan");
        unmap_rc=OS32_ERR_IO;
        check(gfx2_unlock(raw)==OS32_ERR_IO,"raw unmap");
        check(gfx2_mode_set(0,0,1,2,s->sid)==OS32_ERR_IO && !set_count,"raw keep scan");
    } else if (TEST==4) {
        gui=0;
        check(!shutdown_display(gfx_started) && release_count==1 && !a->head[1].binding.alias,"head 1 shutdown");
    } else if (TEST==6 || TEST==7 || TEST==36 || TEST==37) {
        unsigned n=bind_count;
        unsigned gen=a->gen;
        if (TEST==6) {
            GFX2_SurfaceDesc before_raw,before_client,after;
            check(!gfx2_screen_surface(0,0,GFX2_ROLE_CLIENT,&client) && !gfx2_surface_desc(raw,&before_raw) &&
                  !gfx2_surface_desc(client,&before_client),"raw descriptors");
            unsigned reads=row_calls, shows=present_calls;
            set_rc=OS32_ERR_BUSY;
            check(gfx2_mode_set(0,0,1,2,s->sid)==OS32_ERR_BUSY && a->gen==gen &&
                  a->head[0].binding.alias->sid==d && release_count==1 && bind_count==n+1,"rejected packed mode");
            set_rc=0;
            check(!gfx2_mode_set(0,0,1,2,s->sid) && a->head[0].binding.alias->sid!=d &&
                  release_count==2 && bind_count==n+2,"accepted packed mode");
            check(!gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&unused) && unused==raw,"raw alias changed");
            GFX2_HeadInfo info;
            struct gfx2_binding *next=&a->head[0].binding;
            check(!gfx2_head_info(0,0,&info) && info.scanout_sid==s->sid && !gfx2_surface_desc(raw,&after) &&
                  same_desc(&before_raw,&after) && !gfx2_screen_surface(0,0,GFX2_ROLE_CLIENT,&unused) &&
                  unused==client && !gfx2_surface_desc(client,&after) && same_desc(&before_client,&after) &&
                  gfx2_surface_desc(d,&after)==OS32_ERR_STALE && uniform(next->dirty,80*32,0) &&
                  uniform(next->screen.draw.kva,5*PAGE_SIZE,0) && reads==row_calls && shows==present_calls,
                  "successful mode replaces only DRAW and scan");
            check(gfx2_flip(0,0,s->sid,0,1)==OS32_ERR_BUSY,"flip while bound");
            check(gfx2_flip(0,0,a->head[0].binding.alias->sid,0,1)==OS32_ERR_INVAL,"DRAW flip");
        } else {
            bind_rc=OS32_ERR_NOSPC;
            check(gfx2_mode_set(0,0,1,2,s->sid)==OS32_ERR_NOSPC && !set_count &&
                  !release_count && a->head[0].binding.alias->sid==d,"bind reservation failed");
            bind_rc=0; set_rc=TEST==37 ? OS32_ERR_TIMEOUT : OS32_ERR_IO;
            int held=TEST==7;
            stop_results[stop_calls]=held ? OS32_ERR_IO : 0;
            unsigned slots=live_aliases(), frees=packed_frees;
            void *old=a->head[0].binding.screen.ctx;
            s->kva=pixels[7];s->pitch=640;
            GXRect rect={0,0,1,1};
            check(!gfx2_bind_window(1,0,gen,s->sid,s->gen,s->w,s->h) &&
                  !gfx2_copy_window(1,rect,0,0),"live window copy");
            check(gfx2_mode_set(0,0,1,2,s->sid)==set_rc && a->state==(held?GFX2_AD_LOST_HELD:GFX2_AD_LOST) &&
                  a->gen==gen+1 && a->head[0].binding.alias->sid==d && release_count==1 &&
                  last_release!=old && last_release==&ctx_head[bind_count-1] &&
                  slots==live_aliases() && packed_frees==frees+1,"fault abort");
            unsigned reads=row_calls, shows=present_calls;
            u8 dirty[80*32]; kmemcpy(dirty,a->head[0].binding.dirty,sizeof(dirty));
            check(gfx2_copy_window(1,rect,0,0)==OS32_ERR_STALE,"old window");
            GFX2_SurfaceDesc desc;
            void *va; u32 pitch;
            check(gfx2_present_draw(0,0,0,0,1,1)==OS32_ERR_IO &&
                  gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&unused)==OS32_ERR_STALE &&
                  gfx2_surface_desc(d,&desc)==OS32_ERR_STALE,"fault DRAW entries");
            unsigned flags[]={0,GFX2_LOCK_READONLY,GFX2_LOCK_DISCARD};
            for (unsigned i=0;i<3;i++) check(gfx2_lock(d,flags[i],&va,&pitch)==OS32_ERR_STALE,"fault DRAW lock");
            check_fault_entries(d,gen,a->gen);
            check(reads==row_calls && shows==present_calls,"fault side effects");
            for (u32 i=0;i<sizeof(dirty);i++) check(dirty[i]==a->head[0].binding.dirty[i],"fault dirty");
            gui=0;
            check(gfx2_display_leave(0)==(held?OS32_ERR_IO:0) && packed_frees==frees+2 &&
                  release_count==(held?1:2) && (held || last_release==old),"leave after mode fault");
        }
    } else {
        struct gfx2_surf *home=&gfx2_surfs[51];
        *home=*s; home->sid=51;
        int fixed=TEST==26 || TEST==54, empty=TEST==25;
        if (fixed) provider.scan_pool=0;
        if (TEST==24) { home->fmt=GFX2_FMT_XRGB8888; home->w=160; }
        u32 parent_mode=TEST==24 ? 3 : 2;
        if (!empty) {
            check(!gfx2_mode_set(0,0,1,parent_mode,fixed?raw:home->sid),"parent nondefault mode");
            if (!fixed) check(!gfx2_mode_set(0,1,1,2,s->sid),"parent scan");
        }
        gfx2_pal[239]=0x197bce;
        ((u8 *)a->head[0].binding.screen.draw.kva)[14]=93;
        check(!enter_child(),"child enter");
        if (!fixed && !empty) check(s->scan_ref==1 && !a->head[1].scan_sid,"saved scan reference");
        if (TEST==20) {
            unsigned saved=owner; owner=s->owner;
            check(!gfx2_surface_free(s->sid) && s->state==GFX2_ST_CLOSING,"free saved scan");
            owner=saved;
        }
        if (TEST==27) {
            unsigned saved=owner; owner=APP_ID_SHELL;
            check(gfx2_palette_apply(0,239,1,&gfx2_pal[239])==OS32_ERR_BUSY && !pal_count,"parent palette gate");
            owner=saved;
        }
        gfx2_pal[239]=0;
        if (!fixed && !empty) {
            struct gfx2_surf *child_scan=&gfx2_surfs[52];
            *child_scan=(struct gfx2_surf){.sid=52,.owner=owner,.state=GFX2_ST_IDLE,.fmt=1,.w=640,.h=32,
                .pool=GFX2_POOL_SYSMEM,.usage=GFX2_USE_SCANOUT};
            check(!gfx2_mode_set(0,0,1,1,child_scan->sid),"child mode");
        }
        if (TEST==54) {
            u32 display;
            check(!gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&display) &&
                  !gfx2_mode_set(0,0,1,1,display),"child fixed mode");
        }
        unsigned binds=bind_count, releases=release_count, issues=set_count;
        if (TEST==21) palette_rc=OS32_ERR_IO;
        if (TEST==22) bind_rc=OS32_ERR_NOSPC;
        if (TEST==23) present_rc=OS32_ERR_BUSY;
        tracking=1;
        int rc=gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5);
        tracking=0;
        if (TEST>=21 && TEST<=23) {
            check(rc==OS32_ERR_IO && faults && !devres_current() && !a->head[0].binding.alias,
                  "failed restore enters console");
            check(release_count==releases+(TEST==23) && (TEST!=21 || (binds==bind_count && !gfx2_pal[239])),
                  "failed restore releases");
        } else {
            check(rc==1 && pal_count==1 && gfx2_pal[239]==0x197bce && last_present==1 &&
                  ((u8 *)a->head[0].binding.screen.draw.kva)[14]==93,"restored parent");
            if (fixed) {
                u32 display;
                GFX2_SurfaceDesc desc;
                check(!gfx2_screen_surface(0,0,GFX2_ROLE_DISPLAY,&display) &&
                      !gfx2_surface_desc(display,&desc) && desc.sid==display &&
                      a->head[0].scan_sid==(TEST==54 ? display : 0),"fixed DISPLAY");
            }
            check(empty ? (set_count==issues && !a->head[0].scan_sid) :
                  fixed ? (set_count==issues+(TEST==54) &&
                           head_mode[0]==parent_mode && a->head[0].mode_id==parent_mode) :
                  (s->scan_ref==1 && a->head[1].scan_sid==s->sid && last_mode[0]==parent_mode),
                  "restored scan");
            if (!empty && !fixed) {
                u32 colour;
                unsigned saved=owner; owner=APP_ID_SHELL;
                check(!gfx2_palette_get(0,239,1,&colour) && colour==0x197bce,"restored public colour");
                if (TEST!=20) check(!gfx2_surface_free(s->sid) && s->state==GFX2_ST_CLOSING,"free restored scan");
                owner=saved;
                static const enum event expected[]={MODE0,MODE1,PALETTE,BIND,WRITE,PRESENT};
                for (unsigned i=0;i<6;i++) check(events[i]==expected[i],"restore sequence");
                check(nevents==6 &&
                      last_rect.w==a->head[0].binding.alias->w && last_rect.h==32,"restore order");
            }
        }
    }
    passed();
}

/* A stale operation returns before validation, dispatch, or fence publication. */
int gfx2_check_exec(struct gfx2_adapter *a,const struct gfx2_exec *e,u32 *how) { __builtin_trap(); }
u32 gfx2_fence_reserve(struct gfx2_adapter *a) { __builtin_trap(); }
void gfx2_fence_abandon(struct gfx2_adapter *a,u32 f) { __builtin_trap(); }
int gfx2_fence_commit(struct gfx2_adapter *a,u32 f,struct gfx2_surf *dst,struct gfx2_surf *src) { __builtin_trap(); }
void gfx2_fence_commit_fail(struct gfx2_adapter *a,u32 f,struct gfx2_surf *dst,struct gfx2_surf *src,int rc) { __builtin_trap(); }
int gfx2_sysmem_free(struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_gart_free(struct gfx2_adapter *a,struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_heap_free(struct gfx2_heap *heap,u32 offset) { __builtin_trap(); }

/* These 80-byte submissions never run a gfx2_extended pixel operation. */
int gfx2_run_masked(const struct gfx2_exec *e, struct gfx2_rect *t) { __builtin_trap(); }
int gfx2_run_composite(const struct gfx2_ext_exec *r, struct gfx2_rect *t) { __builtin_trap(); }
int gfx2_fence_wait_k(struct gfx2_adapter *a, u32 fence, u32 deadline) { __builtin_trap(); }
