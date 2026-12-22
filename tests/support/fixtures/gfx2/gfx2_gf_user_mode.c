#include "gfx2_gf_display.c"
#include "os32api.h"

static unsigned arena[65536], used, failed_alloc, seen, left;
void *malloc(unsigned n)
{
    unsigned start = used;
    used += (n+3)/4;
    check(used <= sizeof(arena)/4, "arena");
    return arena+start;
}
void *calloc(unsigned n, unsigned size)
{
    if (EXHAUST && state.head[0].mode.id == 6) {
        failed_alloc++;
        return NULL;
    }
    return malloc(n*size);
}
void free(void *ptr) {}
void gfxsync_profile(const GfxSyncCtx *ctx, char out[16]) { *out=0; }
char *strcpy(char *d, const char *s) { kstrcpy(d,s); return d; }
int printf(const char *fmt, ...) { return 0; }
int snprintf(char *d, unsigned n, const char *fmt, ...) { *d=0; return 0; }

static int identity(u32 *app,u32 *ledger,u32 *gen)
{
    *app=*ledger=owner;
    *gen=1;
    return 0;
}
static int generation(u32 a,u32 *gen) { *gen=gfx2_active()->gen; return 0; }
static int leave(u32 a)
{
    left++;
    return gfx2_display_leave(a);
}
static u32 tick(void) { return 0; }
static int key(void)
{
    u32 sid, pixel=0;
    check(state.head[0].mode.id==(DEPTH==16 ? 6 : 7), "wrong timing or connector");
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid),"DRAW");
    submit((GFX2_Op){.op=GFX2_OP_READBACK,.src=sid,.sx=32,.sy=8,.sw=1,.sh=1,
                     .pitch=DEPTH/8,.data=(uptr)&pixel});
    check(DEPTH==16 ? pixel==0xf800 : (pixel&0xffffff)==0xff0000,"red pixel");
    seen++;
    return 13;
}

static KernelAPI calls = {
    .caller_identity=identity,.get_tick=tick,.kbd_trygetkey=key,
    .gfx2_display_enter=gfx2_display_enter,.gfx2_display_leave=leave,
    .gfx2_adapter_count=gfx2_adapter_count,.gfx2_adapter_info=gfx2_adapter_info,
    .gfx2_adapter_gen=generation,.gfx2_caps=gfx2_caps,.gfx2_session_info=gfx2_session_info,
    .gfx2_head_info=gfx2_head_info,.gfx2_connector_info=gfx2_connector_info,
    .gfx2_mode_count=gfx2_mode_count,.gfx2_mode_get=gfx2_mode_get,.gfx2_mode_set=gfx2_mode_set,
    .gfx2_screen_surface=gfx2_screen_surface,.gfx2_surface_desc=gfx2_surface_desc,
    .gfx2_surface_create=gfx2_surface_create,.gfx2_surface_free=gfx2_surface_free,
    .gfx2_check_actual=gfx2_check_actual,.gfx2_submit=gfx2_submit,
    .gfx2_fence_wait=gfx2_fence_wait,.gfx2_fence_query=gfx2_fence_query,
    .gfx2_palette_get=gfx2_palette_get,.gfx2_present_draw=gfx2_present_draw,
};
KernelAPI *kapi=&calls;
int main(int argc, char **argv, KernelAPI *kernel);

void user_start(void)
{
    setup_gf_display();
    capacity=sizeof(scratch)/PAGE_SIZE;
    /* The other connection has identical timing before and after ours. */
    routes[1].head_mask=3;
    struct gf4_mode base=state.modes[0];
    state.nmodes=9;
    for (int i=0;i<9;i++) {
        state.modes[i]=base;
        state.modes[i].id=i+1;
        state.mode_connector[i]=i<2 || i>6;
        state.modes[i].fmt=(i==1 || i==6 || i==8) ? GF3_XRGB8888 : GF3_RGB565;
    }
    state.modes[2].fmt=GF3_INDEX8;
    state.modes[3].t.khz++;
    state.modes[4].t.flags^=GFX2_MODE_NHSYNC;
    state.head[0].mode=home_image.mode=state.modes[2];
    mode.hw_mode=3;
    gfx2_active()->head[0].mode_id=3;
    u32 parent;
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&parent),"parent DRAW");
    check(!appslot_gfx_arm(1), "parent arm");
    appslot_gfx_commit(APP_ID_MIN);
    owner=APP_ID_MIN;
    appslot_switch_to(owner);
    char *args[]={"gfxmodes","test",DEPTH==16 ? "16" : "32"};
    int rc=main(3,args,kapi);
    check(left==1,"close");
    check(gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1,"resume");
    check(!state.head[0].front.off,"restore address");
    check(state.head[0].mode.id==3,"restore id");
    check(rc==EXHAUST && failed_alloc==EXHAUST && seen==!EXHAUST,"command outcome");
    passed();
}
