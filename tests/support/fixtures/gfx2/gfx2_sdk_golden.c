#include "userland/lib/gfx/libos32gfx2.h"
#include "gfx2_sdk_display.inc"
#include "userland/lib/tilemap/libos32tilemap.h"

/* One address space: let lock return the SYSMEM kernel address. */
int __real_caller_access_get_user(struct caller_access *);
int __wrap_caller_access_get_user(struct caller_access *c)
{
    int rc = __real_caller_access_get_user(c);
    c->as = NULL;
    return rc;
}

#ifndef SDK_OF
int paging_gfx2_map(struct addrspace *as,u32 va,u32 pa,u32 n,u32 flags) { __builtin_trap(); }
#endif

/* SDK stack and queue are accessible, locked SYSMEM is outside USER memory. */
int __wrap_ring3_user_range_ok(u32 p,u32 n)
{
#ifndef SDK_OF
    if (p-(u32)pages < sizeof(pages)) return 0;
#endif
    return !!p;
}

int __wrap_ring3_user_range_writable(u32 p,u32 n)
{
    return __wrap_ring3_user_range_ok(p,n);
}

/* Zero-filled, single-run SDK heap. */
static u8 arena[1024*1024] __attribute__((aligned(16)));
static unsigned arena_used;
void *malloc(unsigned n)
{
    check(n <= sizeof(arena)-arena_used,"SDK heap");
    void *p = arena+arena_used;
    arena_used += (n+15)&~15u;
    return p;
}
void *calloc(unsigned n,unsigned size) { return malloc(n*size); }
void free(void *p) {}

static GXSurface *create(int w,int h)
{
    GXSurface *s;
    check(!gfx2_draw_create(&gx,w,h,GFX2_FMT_INDEX8,GX_USAGE_CPU,&s),"create");
    return s;
}

static void read_ank(u8 ch,u8 *pat)
{
    check(ch == 'A',"ANK code");
    for (int i=0;i<16;i++) pat[i]=0x81^i;
}

static void read_kanji(u16 jis,u8 *pat)
{
    check(jis == 0x2422,"JIS code");
    for (int i=0;i<16;i++) {
        pat[2*i]=0x40+i;
        pat[2*i+1]=0xa0-i;
    }
}

static u16 to_jis(u32 cp)
{
    check(cp == 0x3042,"UTF-8 decode");
    return 0x2422;
}

static void kcg(void)
{
    /* gfx_kcg.c direct_glyph, the patterns above at offsets 0 and 8*scale. */
    static const u8 scale1[] = {
        0x81,0x40,0xa0,0x80,0x41,0x9f,0x83,0x42,0x9e,0x82,0x43,0x9d,
        0x85,0x44,0x9c,0x84,0x45,0x9b,0x87,0x46,0x9a,0x86,0x47,0x99,
        0x89,0x48,0x98,0x88,0x49,0x97,0x8b,0x4a,0x96,0x8a,0x4b,0x95,
        0x8d,0x4c,0x94,0x8c,0x4d,0x93,0x8f,0x4e,0x92,0x8e,0x4f,0x91,
    };
    static const u8 scale2[] = {
        0xc0,0x03,0x30,0x00,0xcc,0x00,0xc0,0x03,0x30,0x00,0xcc,0x00,0xc0,0x00,0x30,0x03,0xc3,0xff,0xc0,0x00,0x30,0x03,0xc3,0xff,
        0xc0,0x0f,0x30,0x0c,0xc3,0xfc,0xc0,0x0f,0x30,0x0c,0xc3,0xfc,0xc0,0x0c,0x30,0x0f,0xc3,0xf3,0xc0,0x0c,0x30,0x0f,0xc3,0xf3,
        0xc0,0x33,0x30,0x30,0xc3,0xf0,0xc0,0x33,0x30,0x30,0xc3,0xf0,0xc0,0x30,0x30,0x33,0xc3,0xcf,0xc0,0x30,0x30,0x33,0xc3,0xcf,
        0xc0,0x3f,0x30,0x3c,0xc3,0xcc,0xc0,0x3f,0x30,0x3c,0xc3,0xcc,0xc0,0x3c,0x30,0x3f,0xc3,0xc3,0xc0,0x3c,0x30,0x3f,0xc3,0xc3,
        0xc0,0xc3,0x30,0xc0,0xc3,0xc0,0xc0,0xc3,0x30,0xc0,0xc3,0xc0,0xc0,0xc0,0x30,0xc3,0xc3,0x3f,0xc0,0xc0,0x30,0xc3,0xc3,0x3f,
        0xc0,0xcf,0x30,0xcc,0xc3,0x3c,0xc0,0xcf,0x30,0xcc,0xc3,0x3c,0xc0,0xcc,0x30,0xcf,0xc3,0x33,0xc0,0xcc,0x30,0xcf,0xc3,0x33,
        0xc0,0xf3,0x30,0xf0,0xc3,0x30,0xc0,0xf3,0x30,0xf0,0xc3,0x30,0xc0,0xf0,0x30,0xf3,0xc3,0x0f,0xc0,0xf0,0x30,0xf3,0xc3,0x0f,
        0xc0,0xff,0x30,0xfc,0xc3,0x0c,0xc0,0xff,0x30,0xfc,0xc3,0x0c,0xc0,0xfc,0x30,0xff,0xc3,0x03,0xc0,0xfc,0x30,0xff,0xc3,0x03,
    };
    GXSurface *d = create(50,34);
    GXRect box = {0,0,50,34};
    GXColor fg = {GX_COLOR_INDEX,7}, bg = {GX_COLOR_INDEX,2};
    u8 got[34][50];
    api.kcg_read_ank = read_ank;
    api.kcg_read_kanji = read_kanji;
    api.unicode_to_jis = to_jis;
    for (int s=1;s<=2;s++) {
        const u8 *bits = s == 1 ? scale1 : scale2;
        check(!gfx2_draw_fill(d,box,(GXColor){GX_COLOR_INDEX,5}) &&
              gfx2_draw_kcg_utf8(d,1,1,"Aあ",s,fg,s == 1 ? &bg : NULL) == 24*s,"KCG draw");
        if (s == 2)
            check(queue.count == 3 && queue.ops[1].pitch == s &&
                  queue.ops[2].pitch == 2*s,"FAIL KCG pitch\n");
        check(!gfx2_draw_get(d,box,got,50),"KCG read");
        for (int y=0;y<34;y++)
            for (int x=0;x<50;x++) {
                int want = 5;
                if (x && x<=24*s && y && y<=16*s) {
                    int bit = (y-1)*24*s+x-1;
                    if (bits[bit/8] & (0x80 >> (bit&7))) want = 7;
                    else if (s == 1) want = 2;
                }
                check(got[y][x] == want,"FAIL KCG pixels\n");
            }
    }
    check(!gfx2_draw_free(d),"free KCG");
}

static void sprite(void)
{
    /* gfx_sprite.c + gfx_blt.c, packed 8x2 framebuffer, x=3, key=0. */
    const u8 source[] = {1,0,2,6,0,13};
    const u8 drawn[] = {15,14,13,1,11,2,9,8,7,6,5,6,3,13,1,0};
    const u8 background[] = {15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0};
    u8 got[16];
    GXSprite *spr;
    GXSurface *src = create(3,2), *d = create(8,2);
    GXRect box = {0,0,8,2};
    check(!gfx2_draw_put(src,(GXRect){0,0,3,2},source,3) &&
          !gfx2_draw_sprite_create(&gx,src,(GXColor){GX_COLOR_INDEX,0},&spr) &&
          !gfx2_draw_free(src),"sprite snapshot");
    check(!gfx2_draw_put(d,box,background,8) && !gfx2_draw_sprite_save(d,3,0,spr) &&
          !gfx2_draw_sprite_put(d,3,0,spr) && !gfx2_draw_get(d,box,got,8) &&
          !memcmp(got,drawn,sizeof(got)),"FAIL sprite pixels\n");
    check(!gfx2_draw_fill(d,box,(GXColor){GX_COLOR_INDEX,0}) &&
          !gfx2_draw_sprite_restore(d,3,0,spr) && !gfx2_draw_get(d,box,got,8) &&
          !memcmp(got,background,sizeof(got)),"FAIL sprite restore\n");
    check(!gfx2_draw_sprite_free(spr) && !gfx2_draw_free(d),"free sprite");
}

static void rotate(void)
{
    GXSurface *s = create(3,2);
    u8 pixels[] = {1,2,3,4,0,6};
    GXRect local = {0,0,3,2};
    check(!gfx2_draw_put(s,local,pixels,3),"source");
    static const struct { int cx, angle; u8 want[6]; } cases[] = {
        {17,0,{1,2,2,4,15,15}}, {25,128,{2,15,15,2,15,15}},
        {33,256,{15,15,4,15,15,4}}, {41,64,{2,2,15,1,15,15}},
        {0,0,{1,2,2,4,15,15}}
    };
    for (unsigned i=0;i<5;i++) {
        int cx=cases[i].cx;
        GXRect box={cx ? cx-2 : 0,79,cx ? 5 : 3,4};
        check(!gfx2_draw_fill(&screen,box,(GXColor){GX_COLOR_INDEX,15}) &&
              !gfx2_draw_present(&gx,&box),"sentinel");
        /* One keyed pixel is already dirty, its neighbour is clean. */
        if (!i) check(!gfx2_draw_fill(&screen,(GXRect){cx,81,1,1},
                                      (GXColor){GX_COLOR_INDEX,14}),"pending hole");
        int rc = i==3 ? gfx2_draw_affine(&screen,cx,81,s,64,512,(GXColor){GX_COLOR_INDEX,0})
                      : gfx2_draw_rotated(&screen,cx,81,s,cases[i].angle);
        check(!rc && !gfx2_draw_flush(&gx),"rotation");
        const u8 *dirty=gfx2_active()->head[0].binding.dirty;
        for (int pass=0;pass<2;pass++) {
            if (pass) check(!gfx2_draw_present(&gx,&box),"commit");
            for (int y=79;y<=82;y++) for (int x=box.x;x<box.x+box.w;x++) {
                int col=x-cx+1;
                int want=y>=80 && y<=81 && col>=0 && col<3 ? cases[i].want[3*(y-80)+col] : 15;
                if (!i && x==cx && y==81) want=14;
                if (pass) check(front(x,y)==want,"FAIL rotation front\n");
                else check(!!(dirty[y*((screen.desc.w+7)/8)+x/8] & (128>>(x%8))) ==
                           (want!=15),"FAIL rotation dirty\n");
            }
        }
    }
    /* Right shift on the same surface must sample the original second pixel. */
    u8 got[6];
    const u8 shifted[]={1,1,2,4,4,6};
    check(!gfx2_draw_rotated(s,2,1,s,0) && !gfx2_draw_get(s,local,got,3) &&
          !memcmp(got,shifted,sizeof(got)),"same surface");
    check(!gfx2_draw_free(s),"free");
}

static void canvas200(void)
{
    GXSurface *s=create(640,200);
    check(!gfx2_draw_fill(s,(GXRect){0,0,640,200},(GXColor){GX_COLOR_INDEX,7}),"canvas");
    for (int i=0;i<4;i++)
        check(!gfx2_draw_fill(s,(GXRect){639*(i&1),199*(i/2),1,1},
                              (GXColor){GX_COLOR_INDEX,i+1}),"corner");
    check(!gfx2_draw_present_200(&gx,s),"present 200");
    int w=screen.desc.w, h=screen.desc.h;
    for (int y=0;y<h;y++) {
#ifdef SDK_OF
        if (y<2) continue; /* Protected console rows. Row 2 still samples source row 0. */
#endif
        for (int x=0;x<w;x++) {
            int sx=x*640/w, sy=y*200/h;
            int edge=(sx==0 || sx==639) && (sy==0 || sy==199);
            check(front(x,y)==(edge ? 1+(sx==639)+2*(sy==199) : 7),"FAIL canvas front\n");
        }
    }
    check(!gfx2_draw_free(s),"free canvas");
}

static void raster(void)
{
    static const u32 colors[]={0xff0000,0x00ff00,0x0000ff};
    int w=screen.desc.w, h=screen.desc.h;
    GXSurface *s=create(w,h);
    GXRaster *r;
    check(!gfx2_palette_apply(gx.a,1,3,colors) &&
          !gfx2_draw_fill(s,(GXRect){0,0,w,h},(GXColor){GX_COLOR_INDEX,1}) &&
          !gfx2_draw_raster_open(&gx,&r),"raster setup");
    for (int pass=0;pass<2;pass++) {
        int line=100+pass;
        check(!gfx2_draw_raster_clear(r) &&
              !gfx2_draw_raster_add(r,line,1,(GXColor){GX_COLOR_ARGB,0xff00ff00}) &&
              !gfx2_draw_raster_add(r,line+1,1,(GXColor){GX_COLOR_ARGB,0xff0000ff}) &&
              !gfx2_draw_raster_present(r,pass ? NULL : s),"raster present");
        for (int y=line-1;y<=line+2;y++)
            for (int x=0;x<w;x++)
                check(front(x,y)==(y<line ? 1 : y==line ? 2 : 3),"FAIL raster front\n");
    }
    check(!gfx2_draw_raster_close(r) && !gfx2_draw_free(s),"free raster");
}

static void *tile_alloc(u32 bytes) { return malloc(bytes); }

static void tiles(GXSurface *dst)
{
    u8 data[TILE_TOTAL_SZ], got[16][32];
    api.mem_alloc=tile_alloc;
    api.mem_free=free;
    tilemap_init(&api,&gx,dst);
    tilemap_set_origin(0,16);
    tilemap_set_clip(0,16,32,16);
    for (int i=1;i<=3;i++) {
        kmemset(data,i*0x11,sizeof(data));
        tilemap_define(i,data);
        tilemap_set(0,i-1,0,i);
    }
    tilemap_set_visible(1,1);
    tilemap_compose_btf();
    for (int step=0;step<2;step++) {
        if (step) {
            tilemap_scroll(0,16,0);
            tilemap_scroll(1,16,0);
            tilemap_compose_scroll();
            check(queue.count && queue.ops[0].op == GFX2_OP_COPY &&
                  queue.ops[0].src == dst->desc.sid && queue.ops[0].dst == dst->desc.sid,
                  "FAIL tile copy\n");
        }
        tilemap_present();
        if (dst != &screen) {
            /* Readback itself flushes, so check completion before reading. */
            check(!queue.count,"FAIL tile flush\n");
            check(!gfx2_draw_get(dst,(GXRect){0,16,32,16},got,32),"tile read");
        }
        for (int y=0;y<16;y++)
            for (int x=0;x<32;x++) {
                unsigned pixel=dst == &screen ? front(x,y+16) : got[y][x];
                check(pixel == 1+step+x/16,"FAIL tile pixels\n");
            }
    }
    tilemap_shutdown();
}

void _start(void)
{
    api.gfx2_palette_get=gfx2_palette_get;
    api.gfx2_check_actual=gfx2_check_actual;
    api.gfx2_lock=gfx2_lock;
    api.gfx2_unlock=gfx2_unlock;
#ifdef SDK_OF
    /* Firmware palette for the three exact raster colours. */
    for (int i=0;i<3;i++) clut[i+1][i]=255;
#endif
    bind_display();
    check(!gfx2_session_info(gx.a,&gx.session),"session");
#ifndef SDK_OF
    ring3_in_syscall = 1;
#endif
    sprite();
#ifndef SDK_OF
    ring3_in_syscall = 0;
#endif
    kcg();
    rotate();
    canvas200();
    raster();
    tiles(&screen);
    GXSurface *d=create(32,32);
    tiles(d);
    check(!gfx2_draw_free(d),"free tiles");
    passed();
}
