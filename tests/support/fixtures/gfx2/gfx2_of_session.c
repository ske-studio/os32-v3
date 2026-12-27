#define OF_ROW
#include "overlay_row.h"
#include "layer_private.h"
#include "gfx2_of_model.inc"
#include "../fail.h"
#ifndef GFX2_VIDEO_ALLOC_OF
#include "gfx2_child_sdk.inc"

/* This child never changes gamma, power or the scanout surface. */
int gfx2_draw_gamma(GX *g, unsigned long head, const unsigned short *rgb)
{
    (void)g; (void)head; (void)rgb;
    check(0, "unexpected gamma restore");
    return OS32_ERR_NOSYS;
}

int gfx2_draw_dpms(GX *g, unsigned long head, unsigned long state)
{
    (void)g; (void)head; (void)state;
    check(0, "unexpected DPMS restore");
    return OS32_ERR_NOSYS;
}

int gfx2_draw_flip(GX *g, GXSurface *next)
{
    (void)g; (void)next;
    check(0, "unexpected flip restore");
    return OS32_ERR_NOSYS;
}

/* Exercise reservation arithmetic without programming a synthetic OF mode. */
static void direct_layout(u8 fmt, u32 cpp)
{
    GfxFormatDesc d;
    u32 row, plane, bytes, limit = U32_MAX / cpp;
    check(gfx_format_desc(fmt, &d) && d.bpp == cpp * 8 && !d.indexed &&
          d.planes == 1 && d.bits_per_plane == d.bpp && !d.palette_count, "direct format");
    check(gfx_format_row(fmt, 1, &row) && row == cpp &&
          gfx_format_row(fmt, limit, &row) && row == limit * cpp &&
          !gfx_format_row(fmt, limit + 1, &row) && !gfx_format_row(fmt, 0, &row) &&
          !gfx_format_desc(255, &d) && !gfx_format_row(255, 1, &row) &&
          row == limit * cpp && d.bpp == cpp * 8, "direct row");
    GfxMode m = {.width=640, .height=400, .format=fmt, .pitch=640*cpp};
    check(gfx_mode_layout(&m, &plane, &bytes) && plane == 256000*cpp && bytes == plane,
          "direct minimum");
    struct ledger_surface saved = ledger_surfaces[0];
    u32 display_pages = ledger_surfaces[1].npages;
    ledger_surfaces[0].format = fmt;
    ledger_surfaces[0].npages = ledger_surfaces[1].npages = bytes / PAGE_SIZE;
    check(gfx_mode_fits(g_backend, &m), "exact capacity");
    ledger_surfaces[0].npages--;
    check(!gfx_mode_fits(g_backend, &m), "short CLIENT");
    ledger_surfaces[0] = saved;
    ledger_surfaces[1].npages = display_pages;
    m.pitch += 16;
    check(gfx_mode_layout(&m, &plane, &bytes) && bytes == 256000*cpp + 6400, "direct padding");
    m.pitch -= 17;
    check(!gfx_mode_layout(&m, &plane, &bytes), "short pitch");
    m.pitch = U32_MAX / m.height + 1;
    check(!gfx_mode_layout(&m, &plane, &bytes) && plane == 256000*cpp + 6400 &&
          bytes == plane, "direct overflow");
}
#endif
#include "sys/hal/gfx/v2/gfx2_sw.h"
/* Ordinary surface SW dispatch is outside the DRAW submission path. */
int gfx2_check_exec(struct gfx2_adapter *a,const struct gfx2_exec *e,u32 *how) { __builtin_trap(); }
int gfx2_gart_free(struct gfx2_adapter *a,struct gfx2_surf *s) { __builtin_trap(); }
int gfx2_surf_quarantine(struct gfx2_surf *s) { __builtin_trap(); }
void gfx2_quarantine_drain(struct gfx2_adapter *a) {}
#include "kernel_tick.h"
#include "sys/kern/gfx/osri/gfx_osri.h"
#include "sys/kern/gfx/osri/gfx_osri_view.h"
static int direct;
void display_text_hide(void) { cui = 0; }
void fixture_firmware(struct of_fb_desc *d);

static u8 physical[P*H] __attribute__((aligned(4)));
static u8 clut[256][3];
static struct gfx2_adapter *a=gfx2_adapters;
static u32 sid, fault, calls;
static const u32 *parent_palette;
static unsigned restore_palette_calls, palette_calls;

static unsigned unbinds;
void __real_of_fb_unbind(void);
void __wrap_of_fb_unbind(void)
{
    ++unbinds;
    __real_of_fb_unbind();
}

static int raster_reset;
void __real_display_provider_raster_reset(void);
void __wrap_display_provider_raster_reset(void)
{
    raster_reset = 1;
    __real_display_provider_raster_reset();
}

static int io_set(void *ctx,u32 h,u32 cm,const GFX2_ModeInfo *m,const struct gfx2_surf *s) {
    ++calls;
    return fault ? OS32_ERR_IO : of_fb_v2.mode_set(ctx,h,cm,m,s);
}

static int observe_palette(void *ctx, u32 first, u32 count, const u32 *colors)
{
    ++palette_calls;
    if (parent_palette) {
        ++restore_palette_calls;
        check(!appslot_gui_present_ok() && !DISPLAY_V1_PRESENT_OK(), "palette before grant");
        check(first == 0 && count == 256, "restore palette range");
        check(!memcmp(colors, parent_palette, count * sizeof(*colors)), "restore RGB888 table");
    }
    return of_fb_v2.palette(ctx, first, count, colors);
}

static void read_raw_surfaces(GFX2_SurfaceDesc out[2])
{
    const u32 roles[] = {GFX2_ROLE_DISPLAY, GFX2_ROLE_CLIENT};
    for (unsigned i = 0; i < 2; i++) {
        u32 raw;
        check(!gfx2_screen_surface(0, 0, roles[i], &raw) &&
              !gfx2_surface_desc(raw, &out[i]) && out[i].sid == raw, "read raw surface");
    }
}

static int submit(u32 draw_id,int x,int y,u8 *p,int put)
{
    GFX2_Op op={.op=put?GFX2_OP_HOSTDATA:GFX2_OP_READBACK,.data=(uptr)p,.pitch=1};
    if (put) { op.dst=draw_id; op.dx=x; op.dy=y; op.dw=op.dh=1; }
    else { op.src=draw_id; op.sx=x; op.sy=y; op.sw=op.sh=1; }
    u32 done,f;
    return gfx2_submit(0,&op,1,a->gen,&done,&f);
}
static void commit(int x,int y,u8 v)
{
    check(!submit(sid,x,y,&v,1),"PUT");
    check(!gfx2_present_draw(0,0,x,y,1,1),"present");
}
static u8 get(int x,int y) {
    u8 v=255;
    check(!submit(sid,x,y,&v,0),"GET");
    return v;
}
volatile u32 tick_count;
#ifdef MODE_LAYERS
int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 n)
{
    kmemcpy(dst,src,n);
    return 1;
}

static GFX2_VideoOverlaySet movie;
static void palette_layers(void)
{
    u32 pair, arrow;
    u32 colors[256] = {[3]=0x030000,[4]=0x040000,[6]=0xffffff,[7]=0x800000};
    commit(636,2,3);
    commit(637,2,4);
    check(!gfx2_palette(0,0,256,colors) && physical[2*P+636]==3 &&
          !gfx2_surface_create(0,1,1,GFX2_FMT_XRGB8888,GFX2_POOL_SYSMEM,GFX2_USE_RENDER2D,&pair),
          "OF confirmed background");
    struct gfx2_surf *p=&gfx2_surfs[pair % GFX2_MAX_SURFACES];
    kmemcpy(p->kva,(u8[]){235,128,235,128},4);
    movie=(GFX2_VideoOverlaySet){.h={GFX2_EXT_OVERLAY_SET,sizeof(movie)},
        .f={.fmt=1,.w=2,.h=1,.p={{pair,p->gen}}},.src={0,0,2,1},
        .target={636,2,2,1},.filter=1};
    check(!send_overlay(a,&movie.h) && physical[2*P+636]==255 &&
          !gfx2_surface_create(0,1,1,GFX2_FMT_ARGB8888,GFX2_POOL_SYSMEM,GFX2_USE_RENDER2D,&arrow),
          "OF movie");
    *(u32 *)gfx2_surfs[arrow % GFX2_MAX_SURFACES].kva=0xff800000;
    check(!gfx2_cursor_image(0,0,arrow) && !gfx2_surface_free(arrow) &&
          !gfx2_cursor_move(0,0,636,2) && !gfx2_cursor_show(0,0,1) &&
          physical[2*P+636]==128 && physical[2*P+637]==255,"OF cursor");
    struct layer_head *h=a->head[0].binding.layers;
    struct layer_candidate before[2];
    kmemcpy(before,h->current,sizeof(before));
    check(base_pair(h,636,2,3,4) && mode_entry(0,sid,0) &&
          !memcmp(before,h->current,sizeof(before)) && base_pair(h,636,2,3,4) &&
          physical[2*P+636]==128 && physical[2*P+637]==255,"OF invalid mode unchanged");
    movie.target.x=635;
    check(!send_overlay(a,&movie.h) && !gfx2_cursor_move(0,0,635,2) &&
          physical[2*P+635]==128 && physical[2*P+636]==255 &&
          physical[2*P+637]==4,"OF moved before exchange");
    colors[6]=0x800000;
    colors[7]=0xffffff;
    check(!gfx2_palette(0,6,2,colors+6) && physical[2*P+635]==128 &&
          physical[2*P+636]==255 && physical[2*P+637]==4,"OF exchanged indices");
    movie.target.x=637;
    check(!send_overlay(a,&movie.h) && !gfx2_cursor_move(0,0,637,2),"OF moves");
    commit(637,2,3);
    GFX2_VideoOverlayOff off={.h={GFX2_EXT_OVERLAY_OFF,sizeof(off)}};
    check(!send_overlay(a,&off.h) && physical[2*P+637]==128 && physical[2*P+638]==0 &&
          !gfx2_cursor_show(0,0,0) && physical[2*P+637]==3 && physical[2*P+636]==3 &&
          !gfx2_surface_free(pair),"OF restore confirmed background");
}
#endif
#ifndef GFX2_VIDEO_ALLOC_OF
#include "kbd.h"
#include "vfs.h"
#include "sys/kern/gfx/osri/gfx_osri_boot.h"
static int probe, loads, presents, steps, sent;
static int (*real_present)(int, int, int, int);

int serial_gate_active(void) { return 0; }
int __real_gfx_kernel_framebuffer(struct gfx_kernel_fb *out);
int __wrap_gfx_kernel_framebuffer(struct gfx_kernel_fb *out)
{
    int rc = __real_gfx_kernel_framebuffer(out);
    if (probe == 'h') out->height = 399;
    if (probe == 'f') out->format = 99;
    return rc;
}

int vfs_stat(const char *path, OS32_Stat *st)
{
    return probe == 'F' || kstrcmp(path, SYS_SPLASH_IMAGE) ? OS32_ERR_NOTFOUND : 0;
}

static const char *splash_keys;

int input_peekkey(void)
{
    return splash_keys && *splash_keys ? *splash_keys : -1;
}

/* PPC_SPLASH_DESIGN §4, §8. W=644 rounds x down to 0, S=648, P=652. */
static void splash_case(int which)
{
    setup_surfaces(S*H);
    gui = 0;
    check(!pm_console_text_start() && cui, "splash text start");
    probe = which;
    raster_reset = 0;
    physical[4*P] = 93;
    splash_keys = which == 'G' ? "\033\033x" : "a";
    tick_count = 12 * OS32_TICK_HZ;
    boot_splash_begin();
    tick_count += 2 * OS32_TICK_HZ; /* boot services */
    if (which == 'D') {
        check(!cui && gfx_is_started() && physical[4*P]==17 && physical[4*P+639]==34 &&
              physical[5*P]==51 && physical[5*P+639]==68, "splash center");
    } else if (which == 'E') {
        check(loads==1 && raster_reset && cui, "splash invalid");
    }
    boot_splash_end();
    check(cui && !devres_current(), "splash return");
    if (which == 'D')
        check(steps == 6 && !*splash_keys, "splash deadline");
    else if (which == 'G')
        check(!steps && *splash_keys == 'x', "splash Esc");
    else
        check(!steps && *splash_keys == 'a', "splash skipped");
    if (which == 'F')
        check(!loads && !raster_reset && physical[4*P]==93, "splash absent");
    passed();
}

int osri_load_checked(const char *path, struct gfx_kernel_fb *dst, struct OsriImage *img)
{
    ++loads;
    if (probe == 'E') return OS32_ERR_INVAL;
    kmemset(img, 0, sizeof(*img));
    for (unsigned p=0; p<4; ++p) kmemset(dst->planes[p], 0, GFX_PLANE_SZ);
    for (unsigned y=2; y<=3; ++y) {
        dst->planes[0][y*80] = 0x80;
        dst->planes[3][y*80+79] = 1;
    }
    img->pal[1] = 0x100;
    img->pal[8] = 0x200;
    img->count = probe == 's' ? 0 : 2;
    img->event[0] = (struct OsriEvent){.line=3,.index=1,.rgb444=0x300};
    img->event[1] = (struct OsriEvent){.line=3,.index=8,.rgb444=0x400};
    if (probe == 'b') tick_count += 100;
    return 0;
}

static int observe_present(int x, int y, int w, int h)
{
    ++presents;
    int rc = real_present(x,y,w,h);
    if (probe == 't') tick_count += 100;
    return rc;
}

int input_trygetkey(void)
{
    if (splash_keys && *splash_keys) return *splash_keys++;
    if (probe == 'p') {
        check(physical[0]==0xab && physical[2*P]==17 && physical[2*P+639]==34 &&
              physical[3*P]==51 && physical[3*P+639]==68 && draw[3*S-1]==93, "OSRI pixels");
        return 27;
    }
    if (probe == 's' && steps) return 27;
    return -1;
}

int input_trygetrawkey(void)
{
    if (sent++) return -1;
    if (probe == 'e' && steps < 2) return KBD_RAW_MAKE | 2;
    return 2;
}

void idle_wait_step(void)
{
    check(++steps <= 32, "OSRI deadline");
    sent = 0;
    tick_count += OS32_TICK_HZ;
}

static void playback(int mode, int expected, int waits, int transfers)
{
    probe = mode;
    gui = mode == 'e' || mode == 'r';
    steps = sent = presents = 0;
    unsigned mark = heap_used;
    int rc = gfx_osri_view("rows", 1000, owner);
    heap_used = mark;
    check(rc == expected && steps == waits && presents == transfers, "OSRI deadline");
}

static void osri_cases(int which)
{
    gui = 0;
    real_present = g_backend->present_rect;
    g_backend->present_rect = observe_present;
    if (which == 'b') {
        probe = 'f';
        check(gfx_osri_view("rows",1000,APP_ID_MIN)==OS32_ERR_BUSY, "OSRI owner");
        check(gfx_osri_view("rows",1000,owner)==OS32_ERR_NOSYS && !loads, "OSRI format");
        probe = 'h';
        check(gfx_osri_view("rows",1000,owner)==OS32_ERR_NOSYS && !loads, "OSRI height");
        draw[3*S-1] = 93;
        playback('p', GFX_OSRI_SHOW_CANCELLED, 0, 1);
    } else {
        playback('b', OS32_ERR_AGAIN, 0, 0);
        playback('t', OS32_ERR_AGAIN, 0, 1);
        playback('d', GFX_OSRI_SHOW_DONE, 1, 1);
        playback('e', GFX_OSRI_SHOW_DONE, 31, 1);
        playback('r', GFX_OSRI_SHOW_DONE, 1, 1);
        playback('s', GFX_OSRI_SHOW_CANCELLED, 1, 1);
        appslot_stop_request();
        playback('a', GFX_OSRI_SHOW_CANCELLED, 0, 1);
    }
    passed();
}
#endif
u32 paging_pte_flags(u32 va) { return 0; }
int paging_gfx2_map(struct addrspace *space,u32 va,u32 pa,u32 n,u32 flags) {return 0;}
int gfx2_gart_pfns(const struct gfx2_surf *s,const u32 **p,u32 *n) {__builtin_trap();}
int ring3_user_range_ok(u32 p,u32 n){return 1;}
int ring3_user_range_writable(u32 p,u32 n){return 1;}
#include "sys/hal/gfx/sync/sync_int.h"
int gfxsync_cfg_lookup(const char *key,struct gfxsync_cfg *out){
    if (direct) {out->mode=GFXSYNC_DIRECT; out->read=GFXSYNC_R_DIRECT;}
    return direct ? 0 : OS32_ERR_NOTFOUND;
}
u32 cpu_loops_per_tick(void) {return 1;}
int ledger_owner_new(u32 kind,u32 id,const char *name,u32 *out) { *out=42; return 1; }
int kcg_module_ready(void){return 1;}
static int issue(GFX2_Op *op)
{
    u32 done, fence;
    int rc = gfx2_submit(0, op, 1, a->gen, &done, &fence);
    if (!rc) check(done == 1, "completed command");
    return rc;
}

static struct gfx2_surf *surface(unsigned w, unsigned h)
{
    u32 id;
    check(!gfx2_surface_create(0, w, h, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM, 0, &id),
          "create operand S");
    return &gfx2_surfs[id % GFX2_MAX_SURFACES];
}

enum { X = 40, Y = 20, RW = 16, RH = 8 };

static void check_front(const u8 *expected)
{
    for (unsigned y = 0; y < RH; y++)
        check(!memcmp(physical + (Y+y)*P + X, expected + y*RW, RW), "sparse front");
}

static void clean_present(void)
{
    u32 before = gfx_counters.present_bytes;
    check(!gfx2_present_draw(0,0,0,0,W,H) && gfx_counters.present_bytes == before,
          "clean present wrote physical memory");
}

static void sparse(int keyed, int transparent)
{
    u8 image[RW*RH], front[RW*RH], result[RW*RH], bits[] = {0xa0,0x50};
    for (unsigned i = 0; i < sizeof(image); i++) image[i] = 100+i;
    if (keyed) image[2*RW+6] = 9;
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA,.dst=sid,.dx=X,.dy=Y,.dw=RW,.dh=RH,
                   .pitch=RW,.data=(uptr)image};
    GFX2_Op read = {.op=GFX2_OP_READBACK,.src=sid,.sx=X,.sy=Y,.sw=RW,.sh=RH,
                    .pitch=RW,.data=(uptr)result};
    check(!issue(&put) && !gfx2_present_draw(0,0,0,0,W,H),"initialize sparse region");
    check_front(image);
    GFX2_Op op = {.op=GFX2_OP_MONO,.dst=sid,.dx=X+2,.dy=Y+1,.dw=8,.dh=2,
                  .fg={200,0},.bg={0,GFX2_CX_TRANSPARENT},.pitch=1,.data=(uptr)bits};
    if (keyed) {
        const u8 source[3][7] = {
            {7,9,7,9,0xee,0xee,0xee},
            {9,7,7,9,0xee,0xee,0xee},
            {7,7,7,7,0xee,0xee,0xee}
        };
        struct gfx2_surf *s = surface(7,3);
        check(s->pitch == 8,"keyed COPY source pitch");
        kmemset(s->kva,0xee,3*s->pitch);
        for (unsigned y = 0; y < 3; y++)
            kmemcpy(s->kva+y*s->pitch,source[y],sizeof(source[y]));
        op = (GFX2_Op){.op=GFX2_OP_COPY,.src=s->sid,.dst=sid,.rop=GFX2_ROP_SRCCOPY,
                       .flags=GFX2_F_SRCKEY,.skey={7,7},.dx=X+5,.dy=Y+2,.sw=4,.dw=4,.sh=3,.dh=3};
    }
    if (transparent) bits[0] = bits[1] = 0;
    check(!issue(&op),"sparse submit");
    if (transparent) {
        clean_present();
        check(!issue(&read) && !memcmp(result,image,sizeof(image)),"transparent pixels");
        return;
    }
    for (unsigned y = 0; y < RH; y++) kmemset(draw+(Y+y)*S+X,7,RW);
    check(!of_fb_present(X,Y,RW,RH),"raw fill");
    kmemset(front,7,sizeof(front));
    check_front(front);
    check(!issue(&read) && result[2*RW+6] == image[2*RW+6],"raw preserves DRAW");
    const int mono_points[] = {18,35,20,37}, key_points[] = {38,53,40,56};
    const int *points = keyed ? key_points : mono_points;
    for (int part = 0; part < 2; part++) {
        u32 before = gfx_counters.present_bytes;
        int rc = part ? gfx2_present_draw(0,0,0,0,W,H) : gfx2_present_draw(0,0,op.dx,op.dy,2,2);
        check(!rc && gfx_counters.present_bytes > before,"partial and remaining writes");
        for (int i = 0; i < 2; i++) front[points[2*part+i]] = image[points[2*part+i]] = keyed ? 9 : 200;
        check_front(front);
    }
    clean_present();
    check(!issue(&read) && !memcmp(result,image,sizeof(image)),"sparse DRAW");
}

static void copy_commands(void)
{
    u8 image[RW*RH], expected[RW*RH], result[RW*RH];
    for (unsigned i=0; i<sizeof(image); i++) image[i]=100+i;
    image[RW+2]=image[2*RW+3]=7;
    kmemcpy(expected,image,sizeof(image));
    GFX2_Op put={.op=GFX2_OP_HOSTDATA,.dst=sid,.dx=X,.dy=Y,.dw=RW,.dh=RH,.pitch=RW,.data=(uptr)image};
    GFX2_Op read={.op=GFX2_OP_READBACK,.src=sid,.sx=X,.sy=Y,.sw=RW,.sh=RH,.pitch=RW,.data=(uptr)result};
    GFX2_Op copy={.op=GFX2_OP_COPY,.dst=sid,.src=sid,.rop=GFX2_ROP_SRCCOPY,
        .flags=GFX2_F_SRCKEY,.skey={7,7},.sx=X+1,.sy=Y+1,.dx=X+2,.dy=Y+2,.sw=5,.dw=5,.sh=4,.dh=4};
    for (unsigned y=2;y<6;y++) for (unsigned x=2;x<7;x++) {
        u8 value=image[(y-1)*RW+x-1];
        if (value!=7) expected[y*RW+x]=value;
    }
    check(!issue(&put) && !issue(&copy) && !issue(&read) &&
          !memcmp(result,expected,sizeof(result)),"overlap COPY");
    check(!gfx2_present_draw(0,0,0,0,W,H),"commit overlap");
    struct gfx2_surf *s=surface(3,2);
    copy=(GFX2_Op){.op=GFX2_OP_COPY,.src=sid,.dst=s->sid,.rop=GFX2_ROP_SRCCOPY,
        .sx=X,.sy=Y,.sw=3,.dw=3,.sh=2,.dh=2};
    check(!issue(&copy) && !memcmp(s->kva,expected,3) &&
          !memcmp(s->kva+s->pitch,expected+RW,3),"D to S pitch");
    clean_present();
    GFX2_Op fill={.op=GFX2_OP_FILL,.dst=sid,.dx=X,.dy=Y,.dw=1,.dh=1,.rop=0x55};
    expected[0]^=255;
    check(!issue(&fill) && !issue(&read) &&
          !memcmp(result,expected,sizeof(result)),"invert FILL");
}

static void raw_palette(int which)
{
    draw[2*S]=3;
    draw[2*S+1]=16;
    check(!of_fb_present(0,2,2,1),"raw palette pixels");
    u32 got;
    if (which=='r') {
        check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid), "parent DRAW");
        commit(0,2,3);
        commit(1,2,16);
        u32 saved[256], low=0x7f0000, high=0xa30000, child=0x0c0000;
        check(!gfx2_palette(0,3,1,&low) && !gfx2_palette(0,16,1,&high) &&
              !gfx2_palette_get(0,0,256,saved) && physical[2*P]==127 &&
              physical[2*P+1]==163,"bound parent colors");
        check(!enter_child() && !gfx2_palette(0,3,1,&child) &&
              !gfx2_palette(0,16,1,&child),"raw child colors");
        parent_palette=saved;
        check(gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1,"bound restore");
        parent_palette=NULL;
        check(restore_palette_calls==1,"bound restore palette call count");
        appslot_gfx_owner_exit(APP_ID_MIN);
        owner=APP_ID_SHELL;
        appslot_switch_to(owner);
        check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid),"bound DRAW");
        commit(0,2,3);
        commit(1,2,16);
        check(!gfx2_palette_get(0,3,1,&got) && got==low && physical[2*P]==127 &&
              !gfx2_palette_get(0,16,1,&got) && got==high && physical[2*P+1]==163,
              "bound restored colors");
    } else {
        check(!gfx_lease_palette(16,1,(u8[]){9,0,0}) &&
              !gfx2_palette_get(0,16,1,&got) && got==0x990000 &&
              physical[2*P+1]==153 && physical[2*P]==3,"legacy palette open");
        gfx_set_palette_hal(3,7,0,0);
        u8 r,g,b;
        palette_get(3,&r,&g,&b);
        check(!gfx2_palette_get(0,3,1,&got) && got==0x770000 && physical[2*P]==119 &&
              r==7 && !g && !b,"legacy palette open");
        display_provider_raster_reset();
        check(gfx_lease_palette(16,1,(u8[]){2,0,0})==OS32_ERR_BUSY &&
              !gfx2_palette_get(0,16,1,&got) && got==0x990000 &&
              physical[2*P+1]==153,"legacy 174 closed");
        gfx_set_palette_hal(3,4,0,0);
        check(!gfx2_palette_get(0,3,1,&got) && got==0x770000 &&
              physical[2*P]==119,"legacy 88 closed");
    }
    passed();
}

#ifndef GFX2_VIDEO_ALLOC_OF
#include "sys/kern/exec/shell_service.h"
void font_lease_close_shell(void) {}

static struct overlay_state *parent_video;
static u32 parent_cursor, restoring, repaints, grants;
int __real_layer_repaint_change(struct layer_head *, const struct layer_candidate *, u32);
int __wrap_layer_repaint_change(struct layer_head *h, const struct layer_candidate *c, u32 kind)
{
    if (restoring) {
        check(kind == 2 && c[0].video == &parent_video->image &&
              c[1].cursor.pfn == parent_cursor, "single parent transition");
        ++repaints;
    }
    return __real_layer_repaint_change(h, c, kind);
}

int __real_display_provider_public_init_ok(int);
int __wrap_display_provider_public_init_ok(int id)
{
    if (restoring) {
        struct layer_head *h = a->head[0].binding.layers;
        check(id == APP_ID_SHELL && repaints == 1 && h && h->overlay == parent_video &&
              h->current[0].video == &parent_video->image && physical[2*P+1] == 255 &&
              h->current[1].cursor.pfn == parent_cursor && !h->current[1].visible &&
              h->cursor_owner == LEDGER_OWNER_GSHELL, "layers before grant");
        ++grants;
    }
    return __real_display_provider_public_init_ok(id);
}

static unsigned image_live(u32 pfn)
{
    for (unsigned i = 0; i < 8; ++i)
        if (P2V(pfn * PAGE_SIZE) == store[i]) return used[i];
    return 0;
}

static void parent_layers(int which)
{
    struct layer_head *h = a->head[0].binding.layers;
    struct layer_pages video, cursor;
    u32 white = 0xffffff;
    check(!gfx2_palette(0,255,1,&white) && !pages_alloc(&video,4) &&
          !pages_alloc(&cursor,4), "parent layer pages");
    parent_cursor = cursor.pfn;
    kmemcpy(P2V(video.pfn << 12), (u8[]){235,128,235,128}, 4);
    kmemset(P2V(cursor.pfn << 12), 255, 4);
    GXRect box = {1,2,1,1};
    parent_video = kzalloc(sizeof(*parent_video));
    *parent_video = (struct overlay_state){
        .owner=LEDGER_OWNER_GSHELL,
        .image={.fmt=1,.w=1,.h=1,.n=1,.snapshot={P2V(video.pfn << 12)},.pitch={4},
                .alloc_owner=video.owner,.pfn=video.pfn,.npages=video.n},
        .blit={.src={0,0,1,1},.target=box,.op=3,.filter=1}
    };
    h->overlay = parent_video;
    h->cursor_owner = LEDGER_OWNER_GSHELL;
    check(!layer_set(h,0,&(struct layer_candidate){.visible=1,.box=box,
          .params.target=box,.video=&parent_video->image},1000) &&
          !layer_set(h,1,&(struct layer_candidate){.cursor=cursor,.w=1,.h=1},1000),
          "parent layers");
    check(!enter_child() && image_live(video.pfn) && image_live(cursor.pfn), "parked images");
    u32 child;
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&child), "child bind");
    h = a->head[0].binding.layers;
    check(!h->overlay && !h->current[0].video && !h->current[1].cursor.n &&
          !h->cursor_owner, "empty child layers");
    if (which == 'v') {
        unsigned before = unbinds;
        check(!gfx_exit_stop(APP_ID_MIN,5) && unbinds == before + 1 && !devres_current(), "child STOP");
    }
    restoring = 1;
    refuse_pages = which == 'w';
    int rc = gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5);
    restoring = refuse_pages = 0;
    appslot_gfx_owner_exit(APP_ID_MIN);
    owner = APP_ID_SHELL;
    appslot_switch_to(owner);
    if (which == 'w') {
        check(rc == OS32_ERR_IO && !grants && !repaints &&
              !image_live(video.pfn) && !image_live(cursor.pfn), "drop parked images");
        check(!start_display(0, NULL) && !gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&child) && !enter_child() &&
              gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1, "next empty handoff");
    } else {
        h = a->head[0].binding.layers;
        check(rc == 1 && grants == 1 && image_live(video.pfn) && image_live(cursor.pfn),
              "parent images restored");
        check(!cursor_layer_move(h,3,2) && !cursor_layer_show(h,1) &&
              physical[2*P+3] == 255, "restored arrow");
        shell_service_retire();
        check(!image_live(video.pfn) && !image_live(cursor.pfn) &&
              !h->overlay && !h->cursor_owner, "retired parent images");
    }
    passed();
}
#endif

/* OF boot uses an existing mapping. Refuse each surface in turn. */
#include "sys/arch/ppc/kernel_boot.h"
#include "device_reservation.h"
static int refuse_role, bound_client, committed, mapped, released_client;
const struct pm_rh_fb *pm_rh_full_framebuffer(void)
{
    static const struct pm_rh_fb fb = {.pa=0x40000004,.bytes=P*H,.stride=P,.width=W,.height=H,.depth=8};
    return &fb;
}
static struct ppc_boot_devices boot_dev = {.fb_full_rc=PM_RH_FULL_OK,.fb_va=0x50000004};
const struct ppc_boot_devices *ppc_boot_devices(void)
{
    return &boot_dev;
}
void *platform_vram_va(u32 phys)
{
    return (void *)(uptr)(phys - 0x40000000 + 0x50000000);
}
int ledger_device_commit(u32 group,const struct ledger_resource *r,u32 n,u32 *who,u32 *rid)
{
    check(group == DEVRES_GROUP_FIXED && n == 1 && r->decode_first == 0x40000, "OF reservation");
    committed++;
    *who = LEDGER_OWNER_GFX;
    *rid = 3;
    return 0;
}
int ledger_resource_set_map(u32 rid,u32 first,u32 end)
{
    check(committed && rid == 3 && first == 0x40000 && end-first == (P*H+4+4095)/4096, "OF mapping");
    mapped++;
    return 1;
}
int ledger_surface_create(const struct ledger_surface *sf,u32 *sid)
{
    check(mapped && !bound_client, "OF early bind");
    if (sf->role == refuse_role) return 0;
    ledger_surfaces[sf->role == LEDGER_ROLE_DISPLAY ? 1 : 0] = *sf;
    if (sid) *sid = 1;
    return 1;
}
int ledger_surface_release(u32 sid)
{
    check(sid == 1 && ledger_surfaces[0].role == LEDGER_ROLE_CLIENT, "OF release");
    released_client++;
    return pgalloc_free_n_owner(LEDGER_OWNER_BOOT,ledger_surfaces[0].first,ledger_surfaces[0].npages);
}
static void bind_boot(void) { bound_client++; }

#ifdef TEST_OF_DAC
#include "gfx2_of_dac.c"
#endif

static unsigned live_pages(void)
{
    unsigned sum = 0;
    for (unsigned i=0; i<SLOTS; ++i) sum += used[i];
    return sum;
}

#ifdef BIG_WIDTH
#include "sys/kern/console/fbcon.h"
static void ank(u8 ch, u8 *buf) { kmemset(buf, ch, 16); }
static void kanji(u16 ch, u8 *buf) { kmemset(buf, ch, 32); }

static void text_case(void)
{
    struct fbcon c = {0};
    struct gfx_console_target t = {0};
    KcgModuleApi font = {.read_ank=ank,.read_kanji=kanji};
    check(!gfx_console_open(0,0,&t) && !fbcon_attach(&c,&t,&font,0), "text attach");
    fbcon_cursor_at(&c,1,1);
    fbcon_cursor_shape(&c,1);
    u32 start = gfx_counters.present_bytes;
    fbcon_cursor_shape(&c,0);
    u32 hide = gfx_counters.present_bytes;
    fbcon_putchar(&c,1,1,'A',1,0);
    u32 glyph = gfx_counters.present_bytes;
    fbcon_cursor_shape(&c,1);
    u32 end = gfx_counters.present_bytes;
    fbcon_cursor_shape(&c,0);
    for (int x=0; x<c.geometry.cols; ++x) fbcon_putchar(&c,x,2,'B',1,0);
    fbcon_cursor_shape(&c,1);
    u32 line = gfx_counters.present_bytes;
    fbcon_scroll(&c,c.geometry.rows);
    u32 scroll = gfx_counters.present_bytes;
    FAIL_IF(hide-start != 128 || glyph-hide != 128 || end-glyph != 128, "console cell");
    FAIL_IF(line-end != (W/8+2)*128 || scroll-line != W*46, "console rows");
    static u8 copy[sizeof(physical)];
    kmemcpy(copy,physical,sizeof(copy));
    struct gfx2_surf *s = &gfx2_surfs[t.sid % GFX2_MAX_SURFACES];
    check(c.ready && !a->be->flip(a->ctx,0,s,0,1) &&
          !memcmp(copy,physical,sizeof(copy)), "scroll frame");
    for (int k = 0; k < 4; ++k) {
        fbcon_cursor_shape(&c,0);
        fbcon_putchar(&c,2,1,0x245a,1,1);
        if (k < 2) fbcon_putchar(&c,2+k,1,'A',1,0);
        else if (k == 2) fbcon_putchar(&c,3,1,0x245b,1,1);
        else {
            fbcon_cursor_at(&c,2,1);
            fbcon_cursor_shape(&c,1);
        }
        kmemcpy(copy,physical,sizeof(copy));
        FAIL_IF(a->be->flip(a->ctx,0,s,0,1) ||
                memcmp(copy,physical,sizeof(copy)), "wide console frame");
    }
    u8 *pixels;
    FAIL_IF(gfx_console_lock(&t,&pixels), "console edge lock");
    u8 left = physical[P*4], right = physical[P*4+6];
    kmemset(pixels+4*t.pitch,73,7);
    FAIL_IF(gfx_console_unlock(&t,1,4,5,1) || gfx_console_present(&t) ||
            physical[P*4]!=left || physical[P*4+6]!=right ||
            physical[P*4+1]!=73 || physical[P*4+5]!=73, "console edge");

    /* PowerMac README: TVRAM GRB -> OF RGB332. ank(0x80) lights only pixel 0. */
    struct pm_rh_colors colors = {.foreground=255, .clut=clut};
    u8 ink[8];
    for (unsigned i=0; i<8; i++) ink[i] = text_index(&colors,i);
    fbcon_set_colors(&c,ink,0);
    fbcon_putchar(&c,0,0,0x80,0x41,0);
    fbcon_putchar(&c,0,1,0x80,0x81,0);
    fbcon_putchar(&c,1,0,0x80,FBCON_DEFAULT_ATTR,0);
    fbcon_putchar(&c,2,0,0x80,0x41|FBCON_REVERSE,0);
    FAIL_IF(physical[4*P]!=224 || physical[20*P]!=28 || physical[4*P+8]!=255, "text RGB332");
    FAIL_IF(physical[4*P+16]!=0 || physical[4*P+17]!=224, "text reverse");
    fbcon_scroll(&c,2);
    FAIL_IF(physical[4*P]!=28, "text color scroll");
    colors.foreground = 0;
    FAIL_IF(text_index(&colors,2)!=31 || text_index(&colors,4)!=227, "text inverted CLUT");
    colors.clut = NULL;
    for (unsigned i=0; i<8; i++) ink[i] = text_index(&colors,i);
    fbcon_set_colors(&c,ink,255);
    for (unsigned i=0; i<8; i++) {
        fbcon_putchar(&c,i,0,0x80,(i<<5)|1,0);
        FAIL_IF(physical[4*P+i*8]!=0 || physical[4*P+i*8+1]!=255, "text monochrome");
    }
    passed();
}

static void dirty_case(u32 scan)
{
    unsigned initial = live_pages();
    refuse_pages = 2;
    FAIL_IF(gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid)!=OS32_ERR_NOSPC ||
            live_pages()!=initial, "dirty rollback");
    FAIL_IF(gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid), "dirty bind");
    clean_present();
    unsigned bound = live_pages();
    int x[] = {0,7,8,W-1};
    for (unsigned i=0;i<4;i++) {
        u8 value = 30+i;
        FAIL_IF(submit(sid,x[i],H-1,&value,1), "dirty edge put");
    }
    FAIL_IF(gfx2_present_draw(0,0,7,H-1,2,1) || physical[P*(H-1)] ||
            physical[P*(H-1)+7]!=31 || physical[P*(H-1)+8]!=32 ||
            physical[P*(H-1)+W-1], "dirty middle");
    FAIL_IF(gfx2_present_draw(0,0,0,0,W,H) || physical[P*(H-1)]!=30 ||
            physical[P*(H-1)+W-1]!=33, "dirty endpoints");
    clean_present();
    refuse_pages = 2;
    FAIL_IF(gfx2_mode_set(0,0,1,1,scan)!=OS32_ERR_NOSPC || live_pages()!=bound,
            "dirty mode rollback");
    FAIL_IF(gfx2_mode_set(0,0,1,1,scan) || live_pages()!=bound, "dirty old binding");
    FAIL_IF(gfx2_surface_free(scan), "dirty scan release");
    gui = 0;
    FAIL_IF(gfx2_display_leave(0), "dirty leave");
    gfx2_closing_sweep(a);
    FAIL_IF(live_pages(), "dirty page balance");
    passed();
}
#endif

void drive(int which)
{
#ifdef TEST_OF_DAC
    check_dac(which);
    passed();
#endif
    if (which == 'A' || which == 'B') {
        refuse_role = which == 'A' ? LEDGER_ROLE_CLIENT : LEDGER_ROLE_DISPLAY;
        display_provider_boot_reserve(0, bind_boot);
        check(committed == 1 && mapped == 1 && !used[0] && !bound_client && !of_fb_ready() &&
              released_client == (which == 'B') && !display_provider_key(&gfx_backend_of_fb), "OF boot cleanup");
        passed();
    }
    static GfxBackendV2 ops;
    ops=of_fb_v2;
    ops.mode_set=io_set;
    ops.palette=observe_palette;
    gfx_backend_of_fb.v2=&ops;
    struct of_fb_desc d={.width=W,.height=H,.pitch=P,.bytes=sizeof(physical),.shadow_pitch=S,
        .shadow_bytes=sizeof(draw),.protected_rows=2,.display=physical,.shadow=draw,
        .clut=clut,.palette_allowed=display_provider_present_ok};
    for (unsigned i=0;i<256;i++) clut[i][0]=i;
    kmemset(physical,0xab,sizeof(physical));
    direct = which == 'd';
    u32 absent_index, absent_gen;
    int initial_owner = appslot_gfx_owner();
    check(gfx_enter_for(APP_ID_MIN, GFX2_ENTER_BUILTIN, &absent_index, &absent_gen) == OS32_ERR_NOSYS &&
          appslot_gfx_owner() == initial_owner, "missing OF framebuffer");
    fixture_firmware(&d);
    if (which == 'C') {
        struct surface_query_source source;
        ledger_surfaces[0] = (struct ledger_surface){
            .first=V2P(draw)/PAGE_SIZE, .npages=(S*H+PAGE_SIZE-1)/PAGE_SIZE, .planes=1,
            .format=GFX_FMT_PACKED8, .backing=LEDGER_SB_RAM, .backend=LEDGER_SF_OF_FB,
            .role=LEDGER_ROLE_CLIENT, .pitch=S, .perm_max=LEDGER_PERM_RW,
        };
        ledger_surfaces[1] = ledger_surfaces[0];
        ledger_surfaces[1].role = LEDGER_ROLE_DISPLAY;
        ledger_surfaces[1].first = 1;
        ledger_surfaces[1].backing = LEDGER_SB_VRAM;
        check(!gfx_console_init() && !devres_current(), "OF console start");
        check(gfx_surface_source(LEDGER_ROLE_CLIENT, &source) == OS32_ERR_INVAL &&
              !source.ready, "OF console CLIENT");
        passed();
    }
#ifdef TEST_OF_SPLASH
    if (which >= 'D' && which <= 'G') splash_case(which);
#endif
    setup(S*H);
#ifdef BIG_WIDTH
    if (which == 'T') text_case();
#endif
#ifndef GFX2_VIDEO_ALLOC_OF
    if (which == 'z') {
        direct_layout(GFX_FMT_RGB565, 2);
        direct_layout(GFX_FMT_XRGB8888, 4);
        GX *gx;
        u32 index, generation;
        check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid), "SDK parent DRAW");
        draw[7] = 0x51;
        check(!appslot_gfx_arm(1), "SDK arm");
        appslot_gfx_commit(APP_ID_MIN);
        owner = APP_ID_MIN;
        appslot_switch_to(owner);
        check(!child_open(&gx, &index, &generation), "SDK child");
        check(!gfx2_draw_close(gx), "SDK close");
        check(gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1 && a->head[0].binding.alias, "SDK restore");
        passed();
    }
    if (which=='b' || which=='t') osri_cases(which);
#endif
    if (which == 'y') {
        check(DISPLAY_V1_PRESENT_OK(), "present before stop");
        raster_reset = 0;
        check(!stop_display() && raster_reset, "raster reset on stop");
        check(!DISPLAY_V1_PRESENT_OK() && !DISPLAY_V1_PALETTE_OK(),
              "display gates after stop");
        passed();
    }
    u32 scanid;
    check(!gfx2_surface_create(0,W,H,1,GFX2_POOL_SYSMEM,GFX2_USE_SCANOUT,&scanid),"create scan");
    struct gfx2_surf *s=&gfx2_surfs[scanid & (GFX2_MAX_SURFACES-1)];
#ifdef BIG_WIDTH
    if (which == 'M') dirty_case(scanid);
#endif
    u8 *candidate=s->kva;
    if (which=='r' || which=='s') raw_palette(which);
    if(which=='l'){
        u32 next, completed, failed;
        GFX2_HeadInfo hi;
        check(!gfx2_mode_set(0,0,1,1,scanid) && !gfx2_surface_free(scanid) &&
              s->state==GFX2_ST_CLOSING,"raw CLOSING");
        check(!gfx2_surface_create(0,W,H,1,GFX2_POOL_SYSMEM,GFX2_USE_SCANOUT,&next),"create second S");
        struct gfx2_surf *other=&gfx2_surfs[next & (GFX2_MAX_SURFACES-1)];
        other->kva[2*other->pitch+3]=37;
        check(gfx2_flip(0,0,next,GFX2_FLIP_VBLANK,1)==OS32_ERR_NOSYS,"vblank flip");
        check(!gfx2_flip(0,0,next,0,1) && physical[2*P+3]==37 && !gfx2_head_info(0,0,&hi) &&
              hi.scanout_sid==next && !s->scan_ref && other->scan_ref==1,"raw flip retirement");
        check(!gfx2_fence_query(0,&completed,&failed) && s->state==GFX2_ST_FREE && !s->sys_n,"released S");
        passed();
    }
    check(!a->head[0].binding.alias,"enter allocates no DRAW");
    draw[2*S]=draw[2*S+1]=7;
    check(!of_fb_present(0,2,2,1) && physical[2*P]==7 && physical[2*P+1]==7,"raw C before bind");
    GFX2_SurfaceDesc raw_before[2], raw_after[2];
    read_raw_surfaces(raw_before);
    const u32 sentinel = ~0u;
    sid = sentinel;
    refuse_pages=1;
    check(gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid)==OS32_ERR_NOSPC && physical[2*P]==7,"bind refusal");
    check(sid == sentinel, "refused bind output sid");
    read_raw_surfaces(raw_after);
    check(!memcmp(raw_before, raw_after, sizeof(raw_before)), "refused bind preserves raw surfaces");
    refuse_pages=0;
    u32 before = gfx_counters.present_bytes;
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid),"initial bind");
    check(gfx_counters.present_bytes == before, "initial bind wrote physical memory");
    clean_present();
    check(!get(0,2) && physical[2*P]==7,"bind leaves front");
#ifndef GFX2_VIDEO_ALLOC_OF
    if (which=='x') { palette_layers(); passed(); }
    if (which=='u' || which=='v' || which=='w') parent_layers(which);
#endif
    if (which=='a') {
        u8 v=8, n=3;
        check(!submit(sid,0,2,&v,1) && !submit(sid,1,2,&n,1),"two PUTs");
        owner=APP_ID_MIN;
        appslot_switch_to(owner);
        check(gfx2_present_draw(0,0,1,2,1,1)==OS32_ERR_BUSY &&
              physical[2*P]==7 && physical[2*P+1]==7,"OF foreign present");
        owner=APP_ID_SHELL;
        appslot_switch_to(owner);
        check(!gfx2_present_draw(0,0,1,2,1,1) && physical[2*P]==7 && physical[2*P+1]==3,"partial word");
        struct layer_head *layers = a->head[0].binding.layers;
        if (!white_overlay(layers,1,2,physical+2*P+1)) check(0,"OF video");
        check(get(0,2)==8 && !gfx2_present_draw(0,0,0,2,1,1) && physical[2*P]==8,
              "remaining dirty");
        draw[2*S+1]=6;
        check(!of_fb_present(1,2,1,1) && get(1,2)==3 && physical[2*P]==8 && physical[2*P+1]==6,"raw independent");
        for(unsigned y=0;y<H;y++) for(unsigned x=W;x<P;x++) check(physical[y*P+x]==0xab,"padding");
    } else if (which=='c') {
        const u8 values[]={0,1,127,128,254,255};
        commit(1,2,3);
        for(unsigned i=0;i<6;i++){
            u32 rgb=(u32)values[i]<<16, returned;
            check(!gfx2_palette(0,3,1,&rgb) && !gfx2_palette_get(0,3,1,&returned) &&
                  returned==rgb && physical[2*P+1]==values[i],"RGB888 palette");
        }
        u32 rgb=0xfe0000;
        check(!gfx2_palette(0,4,1,&rgb),"second index");
        check(!gfx2_palette(0,3,1,&rgb),"first index");
        commit(1,2,3);
        commit(2,2,4);
        check(physical[2*P+1]==physical[2*P+2] && get(1,2)==3 && get(2,2)==4,"logical indices");
        rgb=0x2a0000;
        check(!gfx2_palette(0,4,1,&rgb) && physical[2*P+1]==254 && physical[2*P+2]==42,"separate colors");
    } else if (which=='d') {
        u32 raw; void *va; u32 pitch;
        GfxSyncCtx *ctx; u32 actual;
        check(!gfx2_sync_get(a,0,&ctx,&actual) && actual==GFXSYNC_SHADOW,"effective SHADOW");
        const u32 roles[]={GFX2_ROLE_DISPLAY,GFX2_ROLE_CLIENT};
        for(unsigned i=0;i<2;i++)
            check(!gfx2_screen_surface(0,0,roles[i],&raw) &&
                  gfx2_lock(raw,GFX2_LOCK_READONLY,&va,&pitch)==OS32_ERR_INVAL,"raw lock");
        check(gfx2_lock(sid,GFX2_LOCK_READONLY,&va,&pitch)==OS32_ERR_NOSYS &&
              !gfx2_mode_set(0,0,1,1,s->sid) && calls==1,"normal S after lock refusal");
        check(gfx2_lock(s->sid,GFX2_LOCK_READONLY,&va,&pitch)==OS32_ERR_BUSY &&
              gfx2_present(0,0,0,0,1,1)==OS32_ERR_BUSY,"bound SHADOW scan");
    } else if (which=='e' || which=='h') {
        candidate[2*s->pitch]=6;
#ifdef MODE_LAYERS
        struct gfx2_binding *b = &a->head[0].binding;
        struct layer_head *old = b->layers;
        u32 white=0xffffff;
        check(!gfx2_palette(0,255,1,&white) && !edge_video(old,(GXRect){4,2,1,1}) &&
              mode_entry(0,s->sid,0) && physical[2*P+4]==255, "OF mode entry");
        refuse_pages=1;
        check(gfx2_mode_set(0,0,1,1,s->sid)==OS32_ERR_NOSPC && !calls &&
              !reevaluations && b->layers==old && physical[2*P+4]==255, "OF mode allocation");
        refuse_pages=0;
#endif
        check(!gfx2_mode_set(0,0,1,1,s->sid) && calls==1 && physical[2*P]==6,"scan replacement");
        GFX2_HeadInfo hi;
        check(!gfx2_head_info(0,0,&hi) && hi.scanout_sid==s->sid && s->scan_ref==1,"scan reference");
#ifdef MODE_LAYERS
        check(reevaluations==1 && reevaluated==b->layers && b->layers!=old,"OF new layers");
        u32 next;
        u8 pending=9;
        check(!gfx2_surface_create(0,W,H,1,GFX2_POOL_SYSMEM,GFX2_USE_SCANOUT,&next) &&
              !gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid),"OF flip surfaces");
        commit(1,2,8);
        check(!submit(sid,2,2,&pending,1),"OF pending");
        u32 output=gfx_counters.present_bytes;
        check(gfx2_flip(0,0,next,0,1)==OS32_ERR_BUSY && !a->head[0].pend_sid &&
              s->scan_ref==1 && physical[2*P]==6 && b->dirty[2*((W+7)/8)]==0x20 &&
              physical[2*P+1]==8 && physical[2*P+4]==255 &&
              output==gfx_counters.present_bytes,"OF bound flip");
        check(!layer_set(b->layers,0,&(struct layer_candidate){0},1000000) &&
              !gfx2_surface_free(next),"OF remove layer");
#endif
        if (which=='h') {
            check(!gfx2_surface_free(s->sid) && s->state==GFX2_ST_CLOSING,"scan CLOSING");
        } else {
            check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid),"new DRAW");
            u32 color=0x7f0000, high_color=0xa30000, got, saved_palette[256];
            commit(0,0,3); commit(0,2,3);
            commit(1,2,16);
            check(!gfx2_palette(0,3,1,&color) && !gfx2_palette(0,16,1,&high_color) &&
                  !gfx2_palette_get(0,0,256,saved_palette),"parent colors");
            of_fb_scroll(1);
            kmemset(draw,0x52,sizeof(draw));
            unsigned before = unbinds, bound_pages = live_pages();
            check(!enter_child() && unbinds == before,"child enter");
            FAIL_IF(live_pages()!=bound_pages+1, "parent header page");
            u32 defaults[256];
            check(!gfx2_palette_get(0,0,256,defaults), "OF child colors");
            for (unsigned i=0;i<256;i++) check(defaults[i]==i<<16, "OF child CLUT");
            for (unsigned y=0;y<H;y++)
                for (unsigned x=0;x<W;x++)
                    check(physical[y*P+x]==(y<2 ? 0xab : 0), "OF child frame");
            check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid), "OF child DRAW");
            commit(1,2,3);
            check(!physical[2*P] && physical[2*P+1]==3 && !physical[2*P+2],"OF child edge");
            for (unsigned i=0;i<sizeof(draw);i++) check(!draw[i],"OF child CLIENT");
            draw[3*S+1]=3;
            check(!of_fb_present(1,3,2,1) && physical[3*P+1]==3 && !physical[3*P+2],
                  "OF child CLIENT present");
            u32 child_color=0x0c0000;
            check(!gfx2_palette(0,3,1,&child_color) && !gfx2_palette(0,16,1,&child_color),"child palette");
            check(s->scan_ref==2 && a->head[0].scan_sid==s->sid,"saved ref");
            parent_palette=saved_palette;
            check(gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1,"restore return");
            parent_palette=NULL;
            FAIL_IF(live_pages()!=bound_pages, "parent header returned");
            check(restore_palette_calls==1,"restore palette call count");
            appslot_gfx_owner_exit(APP_ID_MIN); owner=APP_ID_SHELL; appslot_switch_to(owner);
            check(!gfx2_head_info(0,0,&hi) && hi.scanout_sid==s->sid && s->scan_ref==1,"restored scan");
            check(a->head[0].binding.alias && !gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid),"parent binding");
            commit(0,0,3);
            commit(0,2,3);
            commit(1,2,16);
            check(!gfx2_palette_get(0,3,1,&got) && got==color && physical[2*P]==127,"restored colors");
            check(!gfx2_palette_get(0,16,1,&got) && got==high_color && physical[2*P+1]==163,
                  "restored high palette index");
            of_fb_scroll(H-2);
            check(physical[2*P]==127,"protected saved index after origin change");
            check(!gfx2_surface_free(s->sid) && s->state==GFX2_ST_CLOSING,"restored scan free");
        }
    } else if(which=='f') {
        u32 gen=a->gen, old=sid;
        fault=1;
        check(gfx2_mode_set(0,0,1,1,s->sid)==OS32_ERR_IO && a->state==GFX2_AD_LOST &&
              a->gen==gen+1 && calls==1 && !of_fb_ready() && !gfx_backend_of_fb.mode_count,"mode fault stop");
        check(gfx2_mode_set(0,0,1,1,s->sid)==OS32_ERR_BUSY && calls==1 && a->gen==gen+1,"LOST grant");
        unsigned before=palette_calls;
        u32 low=gfx2_pal[3], high=gfx2_pal[16];
        check(gfx_lease_palette(16,1,(u8[]){2,0,0})==OS32_ERR_INVAL,"LOST legacy palette");
        gfx_set_palette_hal(3,4,0,0);
        check(palette_calls==before && gfx2_pal[3]==low && gfx2_pal[16]==high,"LOST legacy palette");
        gui=0;
        check(!gfx2_display_leave(0),"LOST leave");
        u32 index; fault=0;
        check(!gfx2_display_enter(0,&index,&gen) && !gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid) &&
              sid!=old && !get(0,2),"LOST enter");
    } else if(which=='g'){
        const u8 values[]={15,16,213,255};
        for(unsigned i=0;i<4;i++){
            u8 v=values[i];
        check(!submit(sid,1,2,&v,1) && get(1,2)==v,"INDEX8 PUT");
        }
    } else if(which=='j'){
        s=surface(3,3);
        candidate=s->kva;
        check(!gfx2_bind_window(1,0,a->gen,s->sid,s->gen,s->w,s->h),"window bind");
        candidate[s->pitch+1]=13;
        candidate[2*s->pitch+1]=9;
        check(!gfx2_copy_window(1,(GXRect){1,1,1,2},2,4) && get(2,4)==13 && get(2,5)==9 &&
              !gfx2_present_draw(0,0,2,4,1,2) && physical[4*P+2]==13 && physical[5*P+2]==9,"window band");
        candidate[s->pitch+1]=16;
        candidate[2*s->pitch+1]=255;
        check(!gfx2_copy_window(1,(GXRect){1,1,1,2},2,4) && get(2,4)==16 && get(2,5)==255 &&
              !gfx2_present_draw(0,0,2,4,1,2) && physical[4*P+2]==16 && physical[5*P+2]==255,"window INDEX8");
    } else if(which=='k'){
        sparse(0,0);
        sparse(1,0);
        sparse(0,1);
    } else if(which=='m'){
        u8 data[128]; kmemset(data,0xa7,sizeof(data));
        check(gfx2_connector_edid(0,0,1,data)==OS32_ERR_INVAL,"EDID block 1");
        check(gfx2_connector_edid(0,0,0,data)==OS32_ERR_NOSYS,"EDID block 0 NOSYS");
        for(unsigned i=0;i<sizeof(data);i++) check(data[i]==0xa7,"EDID buffer");
    } else if(which=='n'){
        GFX2_SurfaceDesc desc;
        void *va; u32 pitch,old=sid;
        const u32 flags[]={GFX2_LOCK_READONLY,0,GFX2_LOCK_DISCARD};
        for(unsigned i=0;i<3;i++) check(gfx2_lock(sid,flags[i],&va,&pitch)==OS32_ERR_NOSYS,"DRAW lock");
        read_raw_surfaces(raw_before);
        check(!gfx2_mode_set(0,0,1,1,s->sid) && gfx2_surface_desc(old,&desc)==OS32_ERR_STALE &&
              !gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid) && !get(1,2),"mode rebind");
        read_raw_surfaces(raw_after);
        check(!memcmp(raw_before, raw_after, sizeof(raw_before)), "mode rebind preserves raw surfaces");
        gui=0;
        check(!gfx2_display_leave(0) && gfx2_surface_desc(sid,&desc)==OS32_ERR_STALE,"CUI leave");
        u32 index, gen;
        check(!gfx2_display_enter(GFX2_ENTER_BUILTIN | 2,&index,&gen) && !gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid),"CUI re-enter");
    } else if(which=='p'){
        copy_commands();
    } else if(which=='q'){
        u32 rgb=0;
        check(!gfx2_palette_get(0,213,1,&rgb) && rgb==0xd50000,"initial firmware CLUT");
        u32 newcolor=0x780000;
        check(!gfx2_palette(0,3,1,&newcolor),"public palette");
        check(palette_get_all()[3].r==7,"legacy red");
        ops=of_fb_v2;
        gui=0;
        unsigned before = unbinds;
        check(!gfx2_display_leave(0) && unbinds == before + 1 && !devres_current(),"unbind");
        target.sid = a->head[0].scan_sid = 1;
        cui = 1;
        lease_cancels = 0;
        gfx_shutdown();
        check(lease_cancels && unbinds == before + 1, "console lease cancellation");
    } else if(which=='o'){
        check(gfx2_gamma(0,0,(u16[768]){0})==OS32_ERR_NOSYS && gfx2_dpms(0,0,0)==OS32_ERR_NOSYS,"gamma DPMS");
        u32 seen;
        check(gfx2_vblank_wait(0,0,0,1,&seen)==OS32_ERR_NOSYS,"public wait");
        GFX2_Caps caps;
        check(!gfx2_caps(0,&caps,sizeof(caps)) && caps.heads==1 && caps.connectors==1 && caps.palette_entries==256 &&
              !caps.gamma_bits && !caps.flip_vblank && !caps.vblank_irq,"fixed caps");
    } else if(which=='i'){
        GFX2_ModeInfo m;
        check(!gfx2_mode_get(0,0,1,0,&m) && m.id==1 && m.reserved==GFX2_POOL_SYSMEM &&
              !gfx2_mode_get(0,0,1,1,&m) && m.id==2 && m.w==640 && m.h==400 &&
              gfx2_mode_get(0,0,1,2,&m)==OS32_ERR_INVAL,"mode enumeration");
        u16 gamma[3*256]={0}; u32 seen=0;
        check(of_fb_v2.gamma(a->ctx,0,gamma)==OS32_ERR_NOSYS && of_fb_v2.dpms(a->ctx,0,0)==OS32_ERR_NOSYS &&
              of_fb_v2.vblank_wait(a->ctx,0,0,0,&seen)==OS32_ERR_NOSYS,"fixed capabilities");
        check(of_fb_v2.flip(a->ctx,0,s,1,0)==OS32_ERR_NOSYS,"vblank flip");
        candidate[2*s->pitch+1]=12;
        check(!of_fb_v2.flip(a->ctx,0,s,0,0) && physical[2*P+1]==12,"SW flip");
    }

    passed();
}

#ifndef GFX2_VIDEO_ALLOC_OF
__asm__(".globl _start\n_start: mov 8(%esp),%eax\n movzbl (%eax),%eax\n push %eax\n call drive");
#endif

int gfx2_gart_alloc(struct gfx2_adapter *a,struct gfx2_surf *s,u32 owner) {__builtin_trap();}

/* These 80-byte submissions never run a gfx2_extended pixel operation. */
int gfx2_run_masked(const struct gfx2_exec *e, struct gfx2_rect *t) { __builtin_trap(); }
int gfx2_run_composite(const struct gfx2_ext_exec *r, struct gfx2_rect *t) { __builtin_trap(); }
