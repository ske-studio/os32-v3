#include "os32api.h"
#include "os32_g3d.h"
#include "os32_gui_client.h"
#include "libos32math.h"
#include "msg/os32_msg.h"
#include "msg_g3ddemo.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define TRY(call) do { int result = (call); if (result) return result; } while (0)

extern int os32gui_set_base_clip(u32 surface, GuiRect16 rect);
extern void os32gui_clear_base_clip(void);

static G3D_Vertex vertices[24];
static unsigned short indices[36], checker[64*64];

static void cube(void)
{
    static const unsigned short order[] = {0,1,2,0,2,3};
    for (int face = 0; face < 6; ++face) {
        int axis = face/2, sign = face & 1 ? -1 : 1;
        float normal[3] = {0};
        normal[axis] = sign;
        for (int j = 0; j < 4; ++j) {
            int u = j == 1 || j == 2, v = j >= 2;
            float p[3];
            p[axis] = sign;
            p[(axis+1)%3] = sign*(2*u-1);
            p[(axis+2)%3] = 2*v-1;
            vertices[4*face+j] = (G3D_Vertex){p[0],p[1],p[2],normal[0],normal[1],normal[2],
                                               0xffffffff,u,v,0,0};
        }
        for (int j = 0; j < 6; ++j) indices[6*face+j] = 4*face + order[j];
    }
}

static int program(G3D *d, u32 stage, const char *text, u32 *id)
{
    u32 code[32], count = stage ? 0 : 1;
    G3D_AsmConst tint;
    GFX2_3dProgram p;
    TRY(g3d_asm(stage, text, &p, code, 32, &tint, &count));
    TRY(g3d_program(d, &p, code, &tint, count, id));
    p.h.bytes = offsetof(GFX2_3dProgram, code);
    p.sid = *id;
    return g3d_state(d, &p.h);
}

static int setup(G3D *d, int w, int h, int programmable, u32 *fp, const char **step)
{
    cube();
    u32 id;
    GFX2_SurfaceSpec spec = {.w=64,.h=64,.d=1,.fmt=GFX2_FMT_RGB565,
                             .usage=GFX2_USE_TEXTURE,.levels=7,.samples=1};
    TRY(g3d_texture(d, &spec, &id));
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) checker[y*64+x] = (x^y)&8 ? 0x4410 : 0xffff;
    TRY(g3d_upload(d, id, 0, 0, 0, checker, 128));
    GFX2_3dTexture tx = {.h={GFX2_EXT_3D_TEXTURE,sizeof(tx)},.sid=id,
                         .min=1,.mag=1,.mip=!g3d_mipmaps(d,id)};
    GFX2_3dRaster rs = {.h={GFX2_EXT_3D_RASTER,sizeof(rs)},
                        .flags=GFX2_RS_SPECULAR | GFX2_RS_FRONT_CCW,.cull=2};
    GFX2_3dDepthStencil ds = {.h={GFX2_EXT_3D_DEPTH_STENCIL,sizeof(ds)},
                              .flags=3,.zfunc=GFX2_CMP_LESS};
    *step = "draw";
    TRY(g3d_state(d, &rs.h));
    TRY(g3d_state(d, &ds.h));
    TRY(g3d_state(d, &tx.h));
    G3D_Light light = {.pos={.5f,.7f,1},.color={1,1,1},.ambient={.25f,.25f,.25f}};
    G3D_Material mat = {{1,1,1,1},{1,1,1,1},{.5f,.5f,.5f,1},16};
    TRY(g3d_lights(d, &light, 1, &mat));
    G3D_Mat projection = {{{1.7320508f*h/w},{0,1.7320508f},{0,0,-10.f/9,-10.f/9},{0,0,-1}}};
    TRY(g3d_matrix(d, 1, &projection));
    if (!programmable) return 0;
    u32 vp;
    TRY(program(d, 1, "MOV o.pos.xyz, in.pos\nRCP o.pos.w, in.pos.w\n"
                     "MOV o.col0, in.col0\nMOV o.col1, in.col1\nMOV o.tex0.xy, in.tex0\n", &vp));
    return program(d, 0, "!tint = {1, 1, 1, 1}\nTEX r1, in.tex0, tex2D 0\n"
                         "MUL r1, r1, in.col0\nADD.sat r1.xyz, r1, in.col1\nMUL o.color, r1, tint\n", fp);
}

static int draw(G3D *d, int a, u32 fp)
{
    float s = isin(2*a)/(float)ISIN_SCALE, c = icos(2*a)/(float)ISIN_SCALE;
    float t = isin(a)/(float)ISIN_SCALE, b = icos(a)/(float)ISIN_SCALE;
    G3D_Mat mv = {{{c,s*t,s*b,0},{0,b,-t,0},{-s,c*t,c*b,-4},{0,0,0,1}}};
    if (fp) {
        float tint[] = {.75f+.25f*s,1,.75f-.25f*s,1};
        TRY(g3d_fp_constant(d, fp, "tint", tint));
    }
    TRY(g3d_clear(d, GFX2_CLEAR_DEPTH | 0x70, 0x00202040, 1, 0));
    TRY(g3d_matrix(d, 0, &mv));
    return g3d_draw(d, GFX2_PRIM_TRIANGLES, vertices, 24, indices, 36);
}

static int attach(KernelAPI *api, GX **g)
{
    int n = api->gfx2_adapter_count();
    for (int a = 0; a < n; ++a) {
        GFX2_AdapterInfo info;
        TRY(api->gfx2_adapter_info(a, &info));
        if (info.flags & GFX2_AF_ACTIVE) return gfx2_draw_attach(a, g);
    }
    return n < 0 ? n : OS32_ERR_NOSYS;
}

static int show(G3D *d, u32 id, GuiEvent *events, int n)
{
    if (!id) return g3d_present(d, 0, 0);
    u32 sid;
    TRY(g3d_frame(d, &sid));
    u32 surface = os32gui_window_surface(id);
    for (int i = 0; i < n; ++i) {
        GuiEvent *e = &events[i];
        if (e->window != id || e->kind != GUI_EV_PAINT) continue;
        TRY(os32gui_set_base_clip(surface, e->payload.rect));
        int rc = os32gui_surface_copy_sid(surface, 0, 0, sid);
        os32gui_clear_base_clip();
        if (rc) return rc;
    }
    return os32gui_commit(id);
}

int main(int argc, char **argv, KernelAPI *api)
{
    os32_msg_bind("app:g3ddemo", api->mem_alloc, MSG_G3DDEMO_BUF_BYTES);
    int timed = 0, programmable = 0, small = 0, flat = 0, mode_rc = 1;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "-t") && !timed) timed = 1;
        else if (!strcmp(argv[i], "-p") && !programmable) programmable = 1;
        else if (!strcmp(argv[i], "-s")) small = 1; /* THROWAWAY: 960x600x16 */
        else if (!strcmp(argv[i], "-n")) flat = 1;  /* THROWAWAY: no depth surface */
        else { printf("%s", os32_msg(M_USAGE)); return 2; }
    }
    int slot = os32gui_shlib_init(api) >= 0 ? os32gui_client_init() : -1;
    int window = slot >= 0;
    GX *g = NULL;
    G3D *d = NULL;
    u32 id = 0, route = 0, fp = 0, colors = 0;
    int w = 256, h = 192, unavailable = 0;
    const char *step = "open";
    int rc = window ? attach(api, &g) : gfx2_draw_enter(0, &g);
    if (!rc && window) {
        step = "window";
        GuiWinSpec spec = {.rect={100,80,260,214},.flags=GUI_WF_DEFAULT,.title="g3ddemo"};
        rc = os32gui_win_create(&spec, &id);
    } else if (!rc) {
        if (small) {
            GFX2_ModeWant want = {.w = 960, .h = 600, .bpp = 16};
            GFX2_ModeInfo mode;
            mode_rc = gfx2_draw_mode_pick(g, &want, &mode);
            if (!mode_rc) mode_rc = gfx2_draw_mode(g, mode.id);
        }
        if (!rc) rc = gfx2_draw_screen_info(g, &w, &h, &colors);
    }
    if (!rc) {
        step = "open";
        rc = g3d_open(g, w, h, programmable ? G3D_ROUTE_PROGRAM : G3D_ROUTE_AUTO, &d);
        unavailable = rc == OS32_ERR_NOSYS;
    }
    if (!rc) rc = g3d_info(d, &route, NULL);
    if (!rc) {
        step = "texture";
        if (flat && route) {
            GFX2_3dTarget t = {.h={GFX2_EXT_3D_TARGET,sizeof(t)},.ncolor=1,.color={{G3D_TARGET_COLOR}}};
            rc = g3d_state(d, &t.h);
        }
        if (!rc) rc = setup(d, w, h, programmable, &fp, &step);
        if (programmable && !strcmp(step, "draw") && rc == OS32_ERR_NOSYS) unavailable = 1;
    }
    u32 start = api->get_tick(), frame = 0;
    while (!rc && (!timed || frame < 100)) {
        GuiEvent events[GUI_RING_CAPACITY];
        int n = 0;
        if (window) {
            step = "window";
            if ((rc = os32gui_wait(1)) < 0) break;
            n = os32gui_poll(events, GUI_RING_CAPACITY, NULL, NULL);
            if (n < 0) { rc = n; break; }
            rc = 0;
            int paint = 0;
            for (int i = 0; i < n; ++i) {
                GuiEvent *e = &events[i];
                if (e->window == id && e->kind == GUI_EV_PAINT) paint = 1;
                if (e->kind == GUI_EV_QUIT || e->kind == GUI_EV_CLOSE ||
                    (e->kind == GUI_EV_KEY && e->sub && !e->payload.key.scan)) goto done;
            }
            if (!paint) { api->sys_yield(); continue; }
        }
        step = "draw";
        rc = draw(d, frame & 511, fp);
        if (rc) break;
        step = "present";
        rc = show(d, id, events, n);
        if (rc) break;
        ++frame;
        if (window && (!timed || frame < 100)) {
            volatile GuiReqInvalidate *req = (void *)(api->shm_base + GUI_SHM_OFFSET +
                (u32)slot * GUI_SLOT_SIZE + GUI_SLOT_REQ_OFF);
            *req = (GuiReqInvalidate){id, {0, 0, w, h}};
            rc = api->gui_call(GUI_OP_INVALIDATE, 0);
            if (rc < 0) break;
            rc = 0;
        } else if (!window) {
            if (api->kbd_trygetkey() == 0x1b) break;
            api->sys_yield();
        }
    }
done:
    start = api->get_tick() - start;
    if (d) { int end = g3d_close(d); if (!rc) rc = end; }
    if (id) { int end = os32gui_win_destroy(id); if (!rc) rc = end; }
    if (g) { int end = gfx2_draw_close(g); if (!rc) rc = end; }
    if (small) printf("SMALL mode rc=%d %dx%d colors=%lu frames=%lu step=%s rc=%d route=%lu\n", mode_rc, w, h, colors, frame, step, rc, route);
    if (unavailable) printf("%s", programmable ? os32_msg(M_NO_DEVICE) : os32_msg(M_NO_CPU));
    else if (rc) os32_msg_printf(M_FAILED, step, rc);
    else if (timed && frame == 100)
        os32_msg_printf(M_TIMING, start*1000/OS32_TICK_HZ,
               route == G3D_ROUTE_CPU ? "cpu" : route == G3D_ROUTE_FIXED ? "fixed" : "program");
    return !!rc;
}
