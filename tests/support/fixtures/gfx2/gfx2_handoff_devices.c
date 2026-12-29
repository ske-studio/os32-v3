/* Host only. Count physical route operations apart from logical stops. */
#ifdef TRI_HANDOFF
static unsigned saves, restores, closes, enables, disables, binds, published_colors;
#include "tri.inc"
static void check_bridge(unsigned writes, unsigned value)
{
    if (writes == 1 && (saves != 1 || restores)) pc98_host_exit(42);
    if (bridge.writes != writes || bridge.dbc != value || bridge.locked || bridge.bad)
        pc98_host_exit(43);
}

static unsigned arms, retirements, enabled_mode;
static int track_arm(int (*restore)(void *), void *ctx, u32 who)
{
    ++arms;
    return arm(restore, ctx, who);
}

int __real_v1_bridge_retire(struct gfx2_adapter *);
int __wrap_v1_bridge_retire(struct gfx2_adapter *a)
{
    if (TRI_PARENT_CASE != 4 && (route_value != 2 || enables != 1 || disables ||
        saves != enables || restores != disables)) pc98_host_exit(48);
    if (TRI_PARENT_CASE != 4) check_bridge(1, 0x8d);
    ++retirements;
    return __real_v1_bridge_retire(a);
}

int __real_gfx_enter_for(int, u32, u32 *, u32 *);
int __wrap_gfx_enter_for(int id, u32 request, u32 *a, u32 *gen)
{
    if (id == APP_ID_SHELL) {
        if (enables == 1 && !disables) check_bridge(1, 0x8d);
        chip.gr[3] = 0x15;
        chip.sr[2] = 0x09;
    }
    int rc = __real_gfx_enter_for(id, request, a, gen);
    if (!rc && id == APP_ID_MIN) {
        if (TRI_PARENT_CASE == 4) check_bridge(2, 0x8f);
        else check_bridge(1, 0x8d);
    }
    if (rc || id != APP_ID_MIN || !PACKED_CHILD) return rc;
    u32 display;
    GFX2_ModeInfo selected;
    if (gfx2_screen_surface(*a, 0, GFX2_ROLE_DISPLAY, &display) ||
        gfx2_mode_get(*a, 0, GFX2_FMT_INDEX8, 1, &selected) ||
        selected.id == TRI_MODE_DEFAULT_ID || gfx2_mode_set(*a, 0, 1, selected.id, display) ||
        last_mode_id != selected.id) pc98_host_exit(46);
    rc = __real_gfx_enter_for(id, request, a, gen);
    if (rc || last_mode_id != selected.id) pc98_host_exit(47);
    const GfxMode *m = g_backend->selected_mode;
    if (selected.id != 6 || !m || m->width != 640 || m->height != 400 ||
        resources.client_bytes != m->pitch * 400) pc98_host_exit(46);
    return 0;
}

void _start(void)
{
    bridge = (struct bwce_model){.id=0x12378086, .dbc=0x8f};
#include "setup.inc"
    check_bridge(1, 0x8d);
    if (arms != 1 || enables != 1 || saves != 1 || route_value != 2) pc98_host_exit(41);
    chip.pc98_initialized = true;
    if (TRI_PARENT_CASE == 4) {
        GFX2_ModeInfo mode;
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
            gfx2_mode_get(a, 0, GFX2_FMT_INDEX8, 1, &mode) || mode.id != 6 ||
            gfx2_mode_set(a, 0, 1, mode.id, display) ||
            gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(50);
        enabled_mode = 0;
        visit_child(a, gen);
        if (enabled_mode != mode.id || last_mode_id != mode.id ||
            resources.display.width != mode.w || resources.display.height != mode.h)
            pc98_host_exit(50);
        pc98_host_exit(0);
    }
    if (DIRECT_PARENT) {
        GFX2_ModeInfo mode;
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display) ||
            gfx2_mode_get(a, 0, GFX2_FMT_RGB565, 1, &mode) ||
            gfx2_mode_set(a, 0, 1, mode.id, display)) pc98_host_exit(46);
    }
    unsigned initial_binds = binds, initial_colors = published_colors;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(4);
    u32 colors[256], restored[256];
    if (PACKED_CHILD) {
        if (gfx2_palette_get(a, 0, 256, colors)) pc98_host_exit(45);
        struct gfx2_binding *b = &gfx2_active()->head[0].binding;
        u8 values[] = {31, 32};
        struct gfx2_rect r = {12, 0, 2, 1};
        if (b->ops->rows(b->screen.ctx, 1, &r, values, 2)) pc98_host_exit(49);
        bb[0][12] = 71;
        bb[0][13] = 72;
        bb[0][1234] = 73;
        dirty_queue.count = 1;
        dirty_queue.rects[0] = (GFX_Rect){3, 4, 5, 6};
    }
    visit_child(a, gen);
    check_bridge(1, 0x8d);
    if (PACKED_CHILD) {
        const GfxMode *m = g_backend->selected_mode;
        if (last_mode_id != 1 || enables != 1 || disables || !m ||
            m->width != 640 || m->height != 480 || resources.client_bytes != m->pitch * 480) pc98_host_exit(41);
        if (gfx2_palette_get(a, 0, 256, restored) || memcmp(colors, restored, sizeof(colors))) pc98_host_exit(45);
        u8 *front = trident_aperture + resources.display.off;
        struct gfx2_binding *b = &gfx2_active()->head[0].binding;
        struct gfx2_rect r = {12, 0, 1, 1};
        u8 value = 93;
        u8 neighbor = front[13];
        u8 client = bb[0][12];
        if (!b->alias || b->ops->rows(b->screen.ctx, 1, &r, &value, 1))
            pc98_host_exit(49);
        gfx2_dirty_mark(b, &r);
        if (gfx2_present_draw(a, 0, 12, 0, 1, 1) || front[12] != 93 ||
            front[13] != neighbor || bb[0][12] != (TRI_DIRECT ? 93 : client)) pc98_host_exit(49);
        if (dirty_queue.count)
            pc98_host_exit(47);
        pc98_host_exit(0);
    }
    if (arms != 1 || retirements != 2 || saves != 1 || restores) pc98_host_exit(42);
    if (enables != 1 || disables || closes != 0 || route_value != 2) pc98_host_exit(43);
    if (last_mode_id != (DIRECT_PARENT ? 8 : 1)) pc98_host_exit(50);
    if (binds != initial_binds + 2 + 2 * CHANGE_FORMAT) pc98_host_exit(45);
    if (TRI_PARENT_CASE == 1 && published_colors != initial_colors + 512) pc98_host_exit(45);
    gui = 0;
    if (gfx_leave_for(owner, a) || route_value || restores != 1 || disables != 1 ||
        devres_current() || closes != 1 || chip.gr[6] != 0x0c ||
        chip.gr[3] != 0x15 || chip.sr[2] != 0x09) pc98_host_exit(44);
    check_bridge(2, 0x8f);
    pc98_host_exit(0);
}

#define TRACE(fn, counter) \
    int __real_##fn(struct trident_device *); \
    int __wrap_##fn(struct trident_device *d) { ++counter; return __real_##fn(d); }
TRACE(trident_state_save, saves)
TRACE(trident_state_restore, restores)
TRACE(trident_close, closes)
int __real_trident_route_enable(struct trident_device *);
int __wrap_trident_route_enable(struct trident_device *d)
{
    ++enables;
    enabled_mode = last_mode_id;
    return __real_trident_route_enable(d);
}
TRACE(trident_route_disable, disables)
TRACE(trident_sync_bind, binds)

void __real_gfx2_pal_set(u32, u32, const u32 *);
void __wrap_gfx2_pal_set(u32 first, u32 count, const u32 *rgb)
{
    if (count == 1) ++published_colors;
    __real_gfx2_pal_set(first, count, rgb);
}

#elif defined(GF_HANDOFF_BACKEND)
#include "sys/dev/video/geforce/backend_geforce.c"
void gf4_probe_after_route(struct gf4_ctx *c) {}
struct gf4_state gf4_display_state;

i32 gf5_service_poll(struct gf5 *f) { __builtin_trap(); }

int install_home(GfxBackend *be)
{
    static const GfxBackend published = {
#include "home.inc"
    };
    if (!published.init || !published.enter || !published.leave || !published.shutdown)
        return 0;
    active = routed = 1;
    be->init = published.init;
    be->present_rect = published.present_rect;
    be->child_defaults = published.child_defaults;
    be->enter = published.enter;
    be->leave = published.leave;
    be->shutdown = published.shutdown;
    return 1;
}
#else
#include "gf.inc"
#include "sys/hal/gfx/v2/gfx2_exec.h"
#include "video_service.h"
#include "gfx_sync.h"
void kprintf(u8 attr, const char *fmt, ...) {}
void pc98_console_set_safe(int safe) {}
void gf_hook_scan_bind(bool active, const struct gf3_surface *s) {}
int gf_foundation_stop(struct gf_foundation *f) { __builtin_trap(); }
int gf2_fifo_pause(struct gf2_chan *ch) { __builtin_trap(); }
void gf2_fifo_resume(struct gf2_chan *ch) { __builtin_trap(); }
int gf2_ramht_add(struct gf2_chan *ch, u32 h, u8 e, u32 o, u32 *c) { __builtin_trap(); }
u32 paging_pte_flags(u32 va) { return 0; }
int __wrap_paging_gfx2_map(struct addrspace *a, u32 va, u32 pa, u32 n, u32 flags)
{
    return 0;
}
int gfxsync_flush(GfxSyncCtx *ctx) { __builtin_trap(); }
int gf_present_rect(const u8 *p, u32 stride, volatile u8 *v, u32 vp, volatile u8 *b,
                    int x, int y, int w, int h, int (*point)(void *), void *arg)
{
    check(stride == width && ((!x && !y && w == width && h == height) ||
          (x == 8 && !y && w == 2 && h == 1)),
          "GF transfer geometry");
    for (int row = y; row < y+h; ++row)
        kmemcpy(scan + row * vp + x, p + row * stride + x, w);
    return 0;
}

int install_home(GfxBackend *);
static unsigned to_gf, to_98, starts;
static unsigned v2_stops, applies;
int __real_gfx2_mode_apply(struct gfx2_adapter *, u32, u32, const GFX2_ModeInfo *, struct gfx2_surf *);
int __wrap_gfx2_mode_apply(struct gfx2_adapter *a, u32 h, u32 mask,
                           const GFX2_ModeInfo *mode, struct gfx2_surf *s)
{
    ++applies;
    return __real_gfx2_mode_apply(a,h,mask,mode,s);
}

enum { raw_scan = HANDOFF_CASE >= 3 && HANDOFF_CASE <= 9 };
int __real_gf_v2_stop(void *);
int __wrap_gf_v2_stop(void *ctx)
{
    check(to_98 == (v2_stops == 1 + raw_scan) && !to_gf && starts == v2_stops, "GF stop order");
    ++v2_stops;
    return __real_gf_v2_stop(ctx);
}
int pc98_route_to_gf(void)
{
    ++to_gf;
    return 0;
}
int pc98_route_to_98(void)
{
    check(!to_gf && !to_98 && v2_stops == 1 + raw_scan, "GF shutdown order");
    ++to_98;
    return 0;
}
int pc98_route_cell_check(void) { return 0; }
int video_mode_info(struct video_device *d, u32 index, struct video_mode *out)
{
    *out = (struct video_mode){.id=1};
    return 0;
}
int video_framebuffer(struct video_device *d, struct video_fb *out)
{
    *out = (struct video_fb){.phys=(uptr)scan, .pitch=pitch};
    return 0;
}
int video_start(struct video_device *d, u32 id, const u8 *rgb)
{
    state.head[0] = home_image;
    gf_hook_scan_changed(0, &home_image.front, 1);
    state.head[1] = (struct gf4_head_image){0};
    return 0;
}
int video_stop(struct video_device *d) { return 0; }
int __real_gf_v2_start(struct gf_v2 *, u32);
int __wrap_gf_v2_start(struct gf_v2 *g, u32 dl)
{
    ++starts;
    int rc = __real_gf_v2_start(g, dl);
    check(!rc, "GF v2 start");
    return rc;
}

/* No vblank between the asynchronous base write and child leave. */
void gf_irq_snapshot(struct gf_foundation *f, struct gf_irq_stats *s)
{
    *s = (struct gf_irq_stats){0};
}
static u32 screen_off, sr_index;
static int write_scan(void *p, u32 bar, u32 reg, u32 bytes, u32 value)
{
    if (reg == 0x6813c8 || reg == 0x6833c8) ++lut_calls;
    if (reg == 0xc23c4) sr_index = value;
    if (reg == 0xc23c5 && sr_index == 1 && (value & 0x20)) screen_off++;
    return cursor_write(p, bar, reg, bytes, value);
}
static int read_scan(void *p, u32 bar, u32 reg, u32 bytes, u32 *value)
{
    if (reg != 0x602800) return cursor_read(p, bar, reg, bytes, value);
    *value = scan_start[1];
    return 0;
}
static i32 scan_changed(void *p, u8 head, const struct gf3_surface *front)
{
    __builtin_trap();
}
/* Stubs: no case here uses cloned outputs. */
i32 gf4_analog_dpms(struct gf4_ctx *c, const struct gf4_route *r, enum gf4_dpms m, u32 dl) { (void)c; (void)r; (void)m; (void)dl; return 0; }
i32 gf4_tmds_dpms(struct gf4_ctx *c, const struct gf4_route *r, enum gf4_dpms m, u32 dl) { (void)c; (void)r; (void)m; (void)dl; return 0; }
i32 gf4_tv_dpms(struct gf4_ctx *c, const struct gf4_route *r, enum gf4_dpms m, u32 dl) { (void)c; (void)r; (void)m; (void)dl; return 0; }
i32 gf4_surface_check(struct gf4_ctx *c, const struct gf3_surface *s, const struct gf4_mode *m)
{
    return s->width == m->t.hd && s->height == m->t.vd && s->fmt == m->fmt ? 0 : GF4_EINVAL;
}

static struct gf3_surface fronts[GF4_HEADS];

static void prepare_parent(struct gfx2_adapter *a)
{
    struct gfx2_rect r = {7,0,1,1};
    for (unsigned h = 0; h < PARENT_HEADS; h++) {
        struct gfx2_binding *b = &a->head[h].binding;
        u8 value = 0x4a + h;
        fronts[h] = state.head[h].front;
        check(!b->ops->rows(b->screen.ctx,1,&r,&value,1), "GF parent write");
        gfx2_dirty_mark(b,&r);
        check(!gfx2_present_draw(0,h,7,0,1,1) && scan[fronts[h].off+7] == value,
              "GF parent commit");
    }
    u32 color = 0x197bce;
    check(!gfx2_palette_apply(0,239,1,&color), "GF saved color");
    kmemset(bb[0],0x52,FRAME_BYTES);
    dirty_queue.count = 1;
    dirty_queue.rects[0] = (GFX_Rect){3,4,5,6};
}

static void check_parent(struct gfx2_adapter *a)
{
    u32 color;
    check(!gfx2_palette_get(0,239,1,&color) && color == 0x197bce, "GF restored color");
    check(!dirty_queue.count && !page_used, "GF parent header returned");
    for (unsigned h = 0; h < PARENT_HEADS; h++) {
        struct gfx2_binding *b = &a->head[h].binding;
        struct gfx2_rect r = {7,0,1,1};
        u8 value = 0;
        check(!memcmp(state.head[h].palette+3*239,(u8[]){0x19,0x7b,0xce},3), "GF restored LUT");
        check(b->alias && !b->ops->rows(b->screen.ctx,0,&r,&value,1), "GF restored DRAW");
    }
}

static void check_home(void)
{
    const GfxMode *m = g_backend->selected_mode;
    struct gf3_surface *s = &state.head[0].front;
    check(m && m->width == s->width && m->height == s->height && m->pitch == s->pitch &&
          m->format == GFX_FMT_PACKED8 && s->fmt == GF3_INDEX8 && state.head[0].mode.id == 1 &&
          gfx2_active()->head[0].mode_id == 1, "GF selected mode and scan");
}

enum { second_width = HANDOFF_CASE == 0 ? 632 : width };

static u32 new_scan(void)
{
    u32 sid;
    check(!gfx2_surface_create(0,second_width,height,GFX2_FMT_INDEX8,GFX2_POOL_VRAM,
                               GFX2_USE_SCANOUT,&sid), "GF scan allocation");
    return sid;
}

void _start(void)
{
    setup_gf_display();
    state.modes[HEAD1_MODE-1].t.hd = second_width;
    static GeforceModuleContext ctx;
    ctx = module;
    ctx.backend = g_backend;
    ctx.height = &gfx_current_height;
    ctx.flip = &gfx_flip_enabled;
    ctx.page = &gfx_display_page;
    geforce_context = &ctx;
    check(install_home(g_backend), "GF published lifecycle");
    gf_hook_scan_changed(0, &home_image.front, 1);
    provider.leave_on_switch = false;
    struct gfx2_adapter *a = gfx2_active();
    a->vram_phys = PAGE_SIZE;
    static const struct gf4_links links = {.scan_changed=scan_changed};
    struct gf4_test_ops ops = display_ops;
    static const struct gf4_test_ops published = {
#include "flip.inc"
    };
    check(published.gamma && published.linear_lut && published.flip != NULL, "GF published flip");
    ops.gamma = published.gamma;
    ops.linear_lut = published.linear_lut;
    ops.flip = published.flip;
    ops.stop_secondary = published.stop_secondary;
    slot = &ops;
    display.links = &links;
    display.epoch = channel.epoch;
    foundation.running = true;
    channel.heads = foundation.wanted_heads = 3;
    foundation.io.read = read_scan;
    foundation.io.write = write_scan;
    u32 sid, parent = 0;
    if (HANDOFF_CASE == 13) {
        u32 saved[2], retired[2];
        struct gfx2_surf *child[2];
        for (u32 h = 0; h < PARENT_HEADS; ++h) {
            saved[h] = new_scan();
            check(!gfx2_mode_set(0,h,1u<<h,h ? HEAD1_MODE : 1,saved[h]) &&
                  !gfx2_screen_surface(0,h,GFX2_ROLE_DRAW,&sid), "GF parent ordinary scans");
        }
        parent_lut_calls = lut_calls;
        check(!enter_child(), "GF child enter for exit");
        for (u32 h = 0; h < PARENT_HEADS; ++h) {
            sid = new_scan();
            check(!gfx2_mode_set(0,h,1u<<h,h ? HEAD1_MODE : 1,sid), "GF child ordinary scans");
            retired[h] = sid;
            child[h] = &gfx2_surfs[sid % GFX2_MAX_SURFACES];
        }
        as.owner = owner;
        check(!gfx_exit_stop(APP_ID_MIN,5) && !gfx2_owner_release(&as), "GF exit release");
        for (u32 h = 0; h < PARENT_HEADS; ++h)
            check(child[h]->scan_ref && child[h]->state == GFX2_ST_QUAR, "GF scan retained");
        check(gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1, "GF exit restore");
        for (u32 h = 0; h < PARENT_HEADS; ++h) {
            check(a->head[h].scan_sid == saved[h], "GF exit sid");
            check(state.head[h].front.width == width && state.head[h].front.height == height, "GF exit size");
            check(!child[h]->scan_ref, "GF exit ref");
            check(child[h]->state != GFX2_ST_QUAR && child[h]->sid != retired[h], "GF exit drained");
        }
        passed();
    }
    if ((HANDOFF_CASE >= 5 && HANDOFF_CASE <= 8) || HANDOFF_CASE >= 16) {
        unsigned h = HANDOFF_CASE == 7;
        u32 fmt = HANDOFF_CASE == 8 ? GFX2_FMT_INDEX8 :
                  HANDOFF_CASE == 16 ? GFX2_FMT_XRGB8888 : GFX2_FMT_RGB565;
        if (h) state.modes[HEAD1_MODE-1].fmt = GF3_RGB565;
        u32 surface;
        check(!gfx2_surface_create(0,width,height,fmt,GFX2_POOL_VRAM,GFX2_USE_SCANOUT,&surface) &&
              !gfx2_mode_set(0,h,1u << h,h ? HEAD1_MODE : fmt,surface), "GF parent scan format");
        if (HANDOFF_CASE != 8)
            check(!gfx2_screen_surface(0,h,GFX2_ROLE_DRAW,&sid), "GF direct DRAW");
        if (HANDOFF_CASE == 6 || HANDOFF_CASE == 8 || HANDOFF_CASE == 17)
            check(!gfx2_mode_set(0,1,2,HEAD1_MODE,new_scan()), "GF sibling scan");
        if (HANDOFF_CASE != 5 && HANDOFF_CASE != 16)
            check(!gfx2_screen_surface(0,1-h,GFX2_ROLE_DRAW,&sid), "GF sibling DRAW");
        if (HANDOFF_CASE == 8) {
            check(!enter_child() && starts == 1 && v2_stops == 1, "GF raw format fallback");
            check(!gfx2_display_leave(0) && gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1 &&
                  a->head[h].scan_sid == surface, "GF format restored");
            passed();
        }
        struct gfx2_binding *b = &a->head[h].binding;
        struct gfx2_rect r = {7,1,1,1};
        u32 pixel = 0x125678, got = 0, cpp = 1u << (fmt-1);
        if (cpp == 2) pixel &= 0xffff;
        check(!b->ops->rows(b->screen.ctx,1,&r,(u8 *)&pixel,cpp), "GF direct write");
        static u16 dark[3*256];
        check(!gfx2_gamma(0,h,dark), "GF parent gamma");
        if (HANDOFF_CASE == 17) fail_layer = 1;
        applies = 0;
        parent_lut_calls = lut_calls;
        int rc = enter_child();
        if (HANDOFF_CASE == 17) {
            check(rc == OS32_ERR_NOSPC && fail_layer == -1, "GF direct rollback");
        } else {
            check(!rc && !starts && !v2_stops && !applies, "GF direct child");
            for (u32 j = 0; j < PARENT_HEADS; j++) {
                GFX2_SurfaceDesc desc;
                check(!gfx2_screen_surface(0,j,GFX2_ROLE_DRAW,&sid) && !gfx2_surface_desc(sid,&desc) &&
                      desc.w == width && desc.h == height && desc.fmt == (j == h ? fmt : GFX2_FMT_INDEX8),
                      "GF inherited DRAW");
            }
            check(state.head[h].gamma[1][123] == 0x7b7b && !gfx2_gamma(0,h,dark), "GF child gamma");
            if (HANDOFF_CASE == 16) {
                u32 color;
                check(gfx2_palette_get(0,0,0,NULL) == 0, "GF direct colors");
                check(!gfx2_mode_set(0,0,1,1,new_scan()) && !gfx2_palette_get(0,239,1,&color) &&
                      color == 0x4e4e4e, "GF indexed default");
            }
            check(!gfx2_display_leave(0) && gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1, "GF direct resume");
        }
        check(a->head[h].scan_sid == surface && state.head[h].gamma[1][123] == 0x7b7b &&
              !b->ops->rows(b->screen.ctx,0,&r,(u8 *)&got,cpp) && b->alias, "GF direct restored");
        if (HANDOFF_CASE == 16) {
            appslot_gfx_owner_exit(APP_ID_MIN);
            owner = APP_ID_SHELL;
            appslot_switch_to(owner);
            fills = 0;
            parent_lut_calls = lut_calls;
            check(!enter_child() && state.head[0].gamma[1][123] == 0x7b7b, "GF next child gamma");
        }
        passed();
    }
    check(!gfx2_screen_surface(0,0,GFX2_ROLE_DRAW,&sid), "GF parent DRAW");
    if (PARENT_HEADS == 2) {
        parent = new_scan();
        check(!gfx2_mode_set(0,1,2,HEAD1_MODE,parent) &&
              (raw_scan || !gfx2_screen_surface(0,1,GFX2_ROLE_DRAW,&sid)), "GF parent second head");
    }
    struct gfx2_surf *locked = &gfx2_surfs[parent & (GFX2_MAX_SURFACES-1)];
    void *va;
    u32 stride;
    if (!raw_scan) prepare_parent(a);
    parent_lut_calls = lut_calls;
    if (HANDOFF_CASE == 14 || HANDOFF_CASE == 15) {
        u32 mode = HANDOFF_CASE == 14 ? 4 : 1;
        check(!enter_child(), "GF single child");
        check(!gfx2_surface_create(0, mode == 4 ? 512 : width, height, GFX2_FMT_INDEX8,
                                   GFX2_POOL_VRAM, GFX2_USE_SCANOUT, &sid) &&
              !gfx2_mode_set(0,0,1,mode,sid), "GF child head 0");
        struct gfx2_surf *child = &gfx2_surfs[sid % GFX2_MAX_SURFACES];
        applies = 0;
        check(!gfx2_display_leave(0) && child->scan_ref, "GF retain child head 0");
        check(gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1, "GF resume home");
        check_home();
        check(applies == 1 && !child->scan_ref && !state.head[0].front.off &&
              !scan_start[0] && a->head[0].conn_mask == 1, "GF home scan");
        check_parent(a);
        passed();
    }
    if (HANDOFF_CASE == 10 || HANDOFF_CASE == 11) {
        fail_layer = HANDOFF_CASE - 10;
        check(enter_child() == OS32_ERR_NOSPC && fail_layer == -1 &&
              appslot_gfx_owner() == APP_ID_SHELL &&
              starts == 1 && v2_stops == 1 && a->head[1].scan_sid == parent &&
              locked->scan_ref == 1 && a->head[0].binding.alias && a->head[1].binding.alias,
              "GF allocation rollback");
        check_parent(a);
        passed();
    }
    if (raw_scan) scan[state.head[1].front.off + 7] = 0x39;
    if (HANDOFF_CASE == 9) {
        u32 pending = new_scan();
        check(!gfx2_flip(0,1,pending,0,1) && a->head[1].pend_sid == pending, "GF parent flip");
        check(!enter_child() && starts == 1 && v2_stops == 1, "GF pending fallback");
        check(!gfx2_display_leave(0) && gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1 &&
              a->head[1].scan_sid == parent && scan[state.head[1].front.off + 7] == 0x39, "GF pending restored");
        passed();
    }
    if (HANDOFF_CASE == 12) {
        as.generation = 1;
        direct = 1;
        for (u32 role = GFX2_ROLE_DISPLAY; role <= GFX2_ROLE_CLIENT; ++role) {
            u32 raw;
            check(!gfx2_screen_surface(0,0,role,&raw), "GF raw alias");
            int rc = gfx2_lock(raw,GFX2_LOCK_DISCARD,&va,&stride);
            check(rc == (role == GFX2_ROLE_DISPLAY ? OS32_ERR_BUSY : 0), "GF alias lock");
        }
        check(!enter_child() && !starts && !v2_stops, "GF revoke before exchange");
        for (u32 role = GFX2_ROLE_DISPLAY; role <= GFX2_ROLE_CLIENT; ++role) {
            struct gfx2_surf *s = gfx2_find_alias(0,0,role);
            check(s && !s->map_as && !s->staging && s->state == GFX2_ST_IDLE, "GF alias revoked");
        }
        passed();
    }
    if (HANDOFF_CASE) {
        as.generation = 1;
        int rc = gfx2_lock(parent, HANDOFF_CASE & 1 ? GFX2_LOCK_READONLY : 0, &va, &stride);
        check(rc == (raw_scan ? 0 : OS32_ERR_BUSY) && !!locked->map_as == raw_scan &&
              !locked->staging, "GF parent scan lock");
    }
    /* Isolate the pending test. The public flip path also requires an unbound head. */
    if (!raw_scan && parent) {
        a->head[1].pend_sid = parent;
        check(!inherit_draw(a,0), "GF pending guard");
        a->head[1].pend_sid = 0;
    }
    u32 old_draw = sid, writes = lut_calls;
    applies = 0;
    if (!raw_scan) {
        kmemset(scan,0x93,sizeof(scan));
        for (unsigned h = 0; h < PARENT_HEADS; h++)
            for (u32 y = 0; y < height; y++)
                kmemset(scan + fronts[h].off + y*fronts[h].pitch,0x4a+h,fronts[h].width);
    }
    check(!enter_child(), "GF child start");
    if (HANDOFF_CASE)
        check(!locked->map_as && !locked->staging && locked->state == GFX2_ST_IDLE,
              "GF scan revoked");
    if (raw_scan) {
        check(starts == 1 && v2_stops == 1, "GF raw fallback");
        check(!gfx2_display_leave(0) && gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1 &&
              a->head[1].scan_sid == parent && scan[state.head[1].front.off + 7] == 0x39, "GF raw restored");
    } else {
        check(lut_calls == writes + PARENT_HEADS && fills == PARENT_HEADS &&
              gf_v2_inst.pal_set, "GF child defaults");
        for (unsigned i = 0; i < FRAME_BYTES; i++) check(!bb[0][i], "GF child CLIENT");
        if (parent && !HANDOFF_CASE)
            check(fronts[1].off && fronts[1].pitch > fronts[1].width, "GF padded scan");
        u32 end = 0;
        for (unsigned h = 0; h < PARENT_HEADS; h++) {
            const struct gf3_surface *s = &fronts[h];
            check(!memcmp(s,&state.head[h].front,sizeof(*s)) && scan_start[h] == s->off &&
                  state.head[h].mode.id == (h ? HEAD1_MODE : 1), "GF child scan");
            for (; end < s->off; end++) check(scan[end] == 0x93, "GF before scan");
            for (u32 y = 0; y < s->height; y++)
                for (u32 x = 0; x < s->pitch; x++)
                    check(scan[end++] == (x < s->width ? 0 : 0x93), "GF child pixels");
        }
        for (; end < sizeof(scan); end++) check(scan[end] == 0x93, "GF after scan");
        check(!gfx2_screen_surface(0,PARENT_HEADS-1,GFX2_ROLE_DRAW,&sid) && sid != old_draw &&
              a->head[1].scan_sid == parent, "GF child DRAW exchange");
        check(!to_98, "GF child to 98");
        check(!to_gf, "GF child to GF");
        check(!starts && !applies, "GF child init");
        for (unsigned h = 0; h < PARENT_HEADS; ++h)
            for (unsigned i = 0; i < 256; ++i) {
                const u8 *rgb = state.head[h].palette + 3*i;
                unsigned x = i-16;
                u32 color = i < 16 ? 0 : i < 232 ?
                    ((x/36)<<16 | (x/6%6)<<8 | x%6)*51 : (8+(i-232)*10)*0x010101;
                check(!memcmp(rgb,gf_v2_inst.pal+3*i,3) && gfx2_pal[i] == color &&
                      color == ((u32)rgb[0]<<16 | rgb[1]<<8 | rgb[2]),
                      "GF child palette");
            }
        check(!v2_stops && !gf_v2_inst.lost, "GF child stop and init");
        check_home();
        struct gfx2_binding *b = &a->head[0].binding;
        struct gfx2_rect r = {8,0,1,1};
        u8 value = 0x62;
        check(!b->ops->rows(b->screen.ctx,1,&r,&value,1), "GF child write");
        gfx2_dirty_mark(b,&r);
        check(!gfx2_present_draw(0,0,8,0,1,1) && !scan[7] &&
              scan[8] == value && !scan[9] && (!parent || !scan[fronts[1].off+8]),
              "GF child partial");
        bb[0][8] = 0x64;
        g_backend->present_rect(8,0,2,1);
        check(scan[8] == 0x64 && !scan[9], "GF child v1 present");
        u32 child = new_scan(), pending = new_scan();
        check(!gfx2_mode_set(0,1,2,HEAD1_MODE,child), "GF child second head");
        struct gfx2_surf *current = &gfx2_surfs[child & (GFX2_MAX_SURFACES-1)];
        struct gfx2_surf *next = &gfx2_surfs[pending & (GFX2_MAX_SURFACES-1)];
        if (!parent)
            check(!gfx2_flip(0,1,pending,0,1) && display.hold[1].pending &&
                  a->head[1].scan_sid == child && a->head[1].pend_sid == pending, "GF pending flip");
        as.generation = 1;
        int rc = gfx2_lock(child, parent ? 0 : GFX2_LOCK_READONLY, &va, &stride);
        check(rc == (parent ? OS32_ERR_BUSY : 0) && !!current->map_as == !parent &&
              !current->staging, "GF child scan lock");
        if (!parent)
            check(!gfx2_lock(pending, 0, &va, &stride) && next->map_as, "GF pending lock");
        check(current->scan_ref && (parent || next->scan_ref) && !gfx2_display_leave(0) &&
              current->scan_ref && (parent || next->scan_ref) && !a->head[1].scan_sid &&
              !a->head[1].pend_sid, "GF child detach");
        check(!current->map_as && !current->staging && !next->map_as &&
              gfx2_unlock(child) == OS32_ERR_INVAL && gfx2_unlock(pending) == OS32_ERR_INVAL,
              "GF child locks revoked");
        check(gfx_resume_parent(APP_ID_SHELL,APP_ID_MIN,5)==1 && !to_98 &&
              !to_gf && starts == 1, "GF parent route");
        check_parent(a);
        check(!current->scan_ref && !next->scan_ref, "GF child detach");
        check(v2_stops == 1 && !gf_v2_inst.lost, "GF parent stop and init");
        check_home();
        check(screen_off == !parent && (parent || !display.hold[1].pending), "GF secondary stop");
        if (parent) check(a->head[1].mode_id == HEAD1_MODE && state.head[1].mode.id == HEAD1_MODE &&
                          state.head[1].front.width == second_width && state.head[1].front.height == height,
                          "GF parent second mode");
        check(a->head[1].scan_sid == parent && state.head[1].enabled == (PARENT_HEADS == 2),
              "GF parent scan");
    }
    appslot_gfx_owner_exit(APP_ID_MIN);
    owner = APP_ID_SHELL;
    appslot_switch_to(APP_ID_SHELL);
    if (HANDOFF_CASE) {
        check(gfx2_unlock(parent) == OS32_ERR_INVAL, "GF parent unlocked");
        if (raw_scan) check(!gfx2_lock(parent, 0, &va, &stride) && !gfx2_unlock(parent),
                            "GF parent scan reacquired");
        else check(gfx2_lock(parent, 0, &va, &stride) == OS32_ERR_BUSY, "GF restored scan");
    }
    gui = 0;
    check(!gfx_leave_for(APP_ID_SHELL,0) && to_98 == 1 && !to_gf && v2_stops == 2 + raw_scan &&
          !devres_current(), "GF CUI");
    passed();
}
#endif
