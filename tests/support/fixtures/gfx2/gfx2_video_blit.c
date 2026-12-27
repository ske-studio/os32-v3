/* D4 §5. Observe USER gfx2_extended through the actual planner, sampler and fences. */
#define GFX2_FIXTURE_REAL_DISPLAY
#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start
#include "video.h"
#include "extended.h"

static GFX2_VideoBlit cmd;
static u8 source[] = {81,90,81,240}, pixels[264];
static u32 rows, dirty, fail_at, waits, transfers, begins, grant = 1, screen_owner = 1;
static struct gfx2_rect bands[3], marks[3];

int __wrap_caller_access_get_user(struct caller_access *out)
{
    *out = (struct caller_access){.origin=CALLER_USER, .owner=app.owner, .as=&app, .app_id=1};
    return 1;
}

int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 n)
{
    if (c->as != &app || src != &cmd || n > sizeof(cmd)) return 0;
    kmemcpy(dst, src, n);
    return 1;
}

int check_caller_read_range(const struct caller_access *c, const void *src, u32 n)
{ __builtin_trap(); }

i32 __wrap_gfx_screen_owner(void) { return screen_owner; }
int __wrap_appslot_gui_present_ok(void) { return grant; }
int __wrap_gfx2_session_info(u32 index, GFX2_SessionInfo *info)
{
    *info = (GFX2_SessionInfo){.colors=16};
    return 0;
}

u32 gfx2_pal[256];
int gfx2_caps_from_v1(struct gfx2_adapter *a, GFX2_Caps *out)
{
    *out=(GFX2_Caps){.heads=1,.max_w=640,.max_h=480,.fmt_surface=1u<<GFX2_FMT_INDEX8,.max_pitch=1024,.pitch_align=1};
    return 0;
}
void gfx2_caps_refresh(struct gfx2_adapter *a) { a->be->caps(a->ctx,&a->caps); }
int gfx2_v1_enum_head(const GfxBackend *v,u32 h,GFX2_HeadInfo *o) { return OS32_ERR_NOSYS; }
int gfx2_v1_enum_conn(const GfxBackend *v,u32 c,GFX2_ConnectorInfo *o) { return OS32_ERR_NOSYS; }
int gfx2_v1_enum_mode(const GfxBackend *v,u32 h,u32 f,u32 i,GFX2_ModeInfo *o) { return OS32_ERR_NOSYS; }
void kfree(void *p) { if (p != read_tile) __builtin_trap(); }

int __real_video_begin(struct gfx2_surf *, u32);
int __wrap_video_begin(struct gfx2_surf *s, u32 access)
{
    begins++;
    return __real_video_begin(s, access);
}

int __real_video_bytes(const struct caller_access *, const struct video_view *,
                       u32, u32, u32, u8 *, u32);
int __wrap_video_bytes(const struct caller_access *c, const struct video_view *v,
                       u32 write, u32 row, u32 off, u8 *buf, u32 len)
{
    transfers++;
    return __real_video_bytes(c, v, write, row, off, buf, len);
}

static int put(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    if (rows >= 3 || ctx != pixels || !write || r->x < 0 || r->x+r->w > 130 ||
        r->h != 1 || r->y || pitch != r->w * (fail_at ? 2u : 1u)) return OS32_ERR_INVAL;
    bands[rows++] = *r;
    if (rows == fail_at) return OS32_ERR_BUSY;
    kmemcpy(pixels + r->x * (fail_at ? 2 : 1), p, pitch);
    return 0;
}

void gfx2_dirty_mark(void *ctx, const struct gfx2_rect *r)
{
    if (dirty < 3) marks[dirty] = *r;
    dirty++;
}

static int state(void *ctx, u32 *completed, u32 *failed)
{
    *completed = *failed = 0;
    return 0;
}

static int timeout(void *ctx, u32 f, u32 dl)
{
    waits++;
    return OS32_ERR_TIMEOUT;
}

static int issue(struct gfx2_adapter *a, int check)
{
    cmd.check = check;
    rows = dirty = begins = transfers = 0;
    return gfx2_extended(a->index, a->gen, &cmd.h);
}

static int no_kva(void *ctx, const struct gfx2_surf *s, u8 **va)
{
    return OS32_ERR_NOSYS;
}

static int mapped_blit(struct gfx2_adapter *a, u32 src, u32 dst, int hidden)
{
    u32 pools[] = {src, dst}, sid[2], va[2];
    struct gfx2_surf *surface[2];
    for (int i = 0; i < 2; i++) {
        int rc;
        u32 fmt = i ? GFX2_FMT_RGB565 : GFX2_FMT_XRGB8888;
        if (gfx2_surface_create(a->index, i ? 4 : 1, 2, fmt, pools[i],
                                GFX2_USE_RENDER2D, &sid[i])) return 1;
        struct gfx2_surf *s = gfx2_surf_get(sid[i], app.owner, &rc);
        if (!s) return 1;
        surface[i] = s;
        if (pools[i] == GFX2_POOL_GART) {
            if (s->map_as != &app || !s->map_va || s->kva) return 1;
            va[i] = s->map_va;
            if (hidden) gfx2_map_detach(s);
        } else if (pools[i] == GFX2_POOL_VRAM) {
            if (s->kva) return 1;
        } else if (gfx2_map(s, &app, &va[i])) return 1;
    }
    cmd = (GFX2_VideoBlit){.h={7,sizeof(cmd)}, .f={1,2,2,{{sid[0],surface[0]->gen}}},
        .dst={sid[1],surface[1]->gen}, .src={0,0,2,2}, .target={1,0,2,2},
        .op=GFX2_VIDEO_OP_CONVERT};
    if (!hidden) {
        static const u8 yuy2[][4] = {{16,128,235,128}, {81,90,81,240}};
        for (int y = 0; y < 2; y++)
            kmemcpy((u8 *)(uptr)va[0] + y * surface[0]->pitch, yuy2[y], 4);
        kmemset((u8 *)(uptr)va[1], 0x55, surface[1]->bytes);
    }
    for (int check = 1; check >= 0; check--) {
        int rc = issue(a, check);
        if (waits || rows || dirty || ((hidden || check) && (begins || transfers))) return 13;
        if (hidden) {
            if (rc != (check ? 0 : OS32_ERR_NOSYS)) return 13;
            continue;
        }
        if (rc != (check ? GFX2_HOW_SW : 0) || (!check && begins != 2)) return 13;
        static const u8 expected[][4] = {{0,0,255,255}, {0,248,0,248}};
        for (u32 j = 0; j < surface[1]->bytes; j++) {
            u32 y = j / surface[1]->pitch, x = j % surface[1]->pitch;
            u8 want = !check && y < 2 && x >= 2 && x < 6 ? expected[y][x-2] : 0x55;
            if (((u8 *)(uptr)va[1])[j] != want) return 14;
        }
    }
    return gfx2_surface_free(sid[0]) || gfx2_surface_free(sid[1]) ? 1 : 0;
}

static int cases(void)
{
    fd = host_call(356, (uptr)"blit", 0);
    if (fd < 0 || host_call(93, fd, PAGES * PAGE_SIZE) ||
        map_pages(PHYS, PAGES * PAGE_SIZE, 0)) return 1;
    if (gfx2_adapter_register(display_provider_for(&v1), GFX2_AF_ACTIVE)) return 1;
    struct gfx2_adapter *a = gfx2_active();
    GfxBackendV2 device = gfx2_v1_shim;
    device.alloc = device.release = surf_ok;
    device.gart_bind = bind;
    device.gart_unbind = unbind;
    device.stop = stop;
    device.kva = no_kva;
    device.fence_state = state;
    device.fence_wait = timeout;
    a->be = &device;
    a->caps.gart_bytes = PAGES * PAGE_SIZE;
    a->caps.fmt_surface |= (1u << GFX2_FMT_RGB565) | (1u << GFX2_FMT_XRGB8888);
    a->caps.pitch_align = 16;
    a->caps.offset_align = PAGE_SIZE;
    a->vram_phys = PHYS;
    if (gfx2_heap_init(&a->heap, 0, PAGES * PAGE_SIZE)) return 1;
    const u32 pools[] = {GFX2_POOL_GART, GFX2_POOL_GART, GFX2_POOL_VRAM};
    for (int i = 0; i < 3; i++) {
        int rc = mapped_blit(a, pools[i], GFX2_POOL_SYSMEM, i != 0);
        if (rc) return rc;
        rc = mapped_blit(a, GFX2_POOL_SYSMEM, pools[i], i != 0);
        if (rc) return rc;
    }
    struct gfx2_surf *s = &gfx2_surfs[1], *d = &gfx2_surfs[2];
    *s = (struct gfx2_surf){.adapter=a->index, .sid=1, .gen=3, .owner=app.owner,
        .state=GFX2_ST_IDLE, .fmt=GFX2_FMT_XRGB8888, .w=1, .h=1, .pitch=4, .bytes=4,
        .pool=GFX2_POOL_SYSMEM, .kva=source};
    *d = (struct gfx2_surf){.adapter=a->index, .sid=2, .gen=4, .owner=app.owner,
        .state=GFX2_ST_IDLE, .fmt=GFX2_FMT_RGB565, .w=130, .h=1, .pitch=264, .bytes=264,
        .pool=GFX2_POOL_SYSMEM, .kva=pixels};
    cmd = (GFX2_VideoBlit){.h={7,sizeof(cmd)}, .f={1,2,1,{{1,3}}}, .dst={2,4},
        .src={0,0,2,1}, .target={1,0,2,1}, .op=GFX2_VIDEO_OP_CONVERT,
        .correct=1, .matrix={[2]=256,[5]=256,[8]=256}};
    kmemset(pixels, 0x55, sizeof(pixels));
    if (issue(a,1) != GFX2_HOW_SW || begins || transfers || issue(a,0) || begins != 2) return 1;
    for (u32 i = 0; i < sizeof(pixels); i++)
        if (pixels[i] != (i >= 2 && i < 6 ? (i & 1 ? 0 : 31) : 0x55)) return 2;
    /* Y=124 gives 126. Blue +2 reaches 128, but 565 first gives 123+2. */
    static u8 gray[] = {124,128,124,128};
    s->kva = gray;
    cmd.matrix[11] = 512;
    if (issue(a,0)) return 1;
    for (u32 i = 2; i < 6; i++)
        if (pixels[i] != (i & 1 ? 0x7b : 0xf0)) return 2;
    s->kva = source;
    cmd.matrix[11] = 0;
    d->scan_ref = 1;
    a->head[0].pend_sid = d->sid;
    if (issue(a,0) != OS32_ERR_BUSY || begins) return 3;
    a->head[0].pend_sid = 0;
    a->head[0].scan_sid = d->sid;
    if (issue(a,1) != OS32_ERR_BUSY || begins) return 3;
    a->head[0].scan_sid = d->scan_ref = 0;
    d->fmt = GFX2_FMT_A8;
    if (issue(a,1) || issue(a,0) != OS32_ERR_NOSYS || begins) return 4;
    cmd.target.x = 0x7fffffff;
    if (issue(a,0) || begins || rows || dirty || transfers) return 4;

    static const struct native_ops ops = {.rows=put};
    struct gfx2_binding *binding = &a->head[0].binding;
    *binding = (struct gfx2_binding){.alias=d, .generation=a->gen, .ops=&ops,
        .screen={.ctx=pixels, .display_fmt=GFX2_FMT_PLANAR4, .transfer_fmt=GFX2_FMT_INDEX8}};
    d->owner = GFX2_OWNER_SCREEN;
    d->flags = GFX2_SF_ALIAS;
    d->role = GFX2_ROLE_DRAW;
    d->fmt = GFX2_FMT_PLANAR4;
    if (issue(a,0) || begins || rows || dirty || transfers) return 4;
    cmd.target = (GXRect){0,0,130,1};
    cmd.op = GFX2_VIDEO_OP_BLIT;
    cmd.filter = GFX2_VIDEO_FILTER_NEAREST;
    screen_owner = 2;
    if (issue(a,0) != OS32_ERR_BUSY || rows || begins) return 5;
    screen_owner = 1;
    grant = 0;
    if (issue(a,0) != OS32_ERR_BUSY || rows || begins) return 6;
    grant = 1;
    gfx2_pal[3] = gfx2_pal[7] = 0xfe;
    gfx2_pal[16] = 0xff;
    if (issue(a,0) || rows != 3 || dirty != 3) return 7;
    for (u32 i = 0; i < 130; i++) if (pixels[i] != 3) return 7;
    for (int i = 0; i < 3; i++)
        if (bands[i].x != 64*i || bands[i].w != (i == 2 ? 2 : 64) ||
            marks[i].x != bands[i].x || marks[i].w != bands[i].w) return 7;

    u32 gen = a->gen;
    binding->screen.display_fmt = binding->screen.transfer_fmt = GFX2_FMT_RGB565;
    fail_at = 2;
    kmemset(pixels, 0x55, sizeof(pixels));
    int rc = issue(a,0);
    if (rows != 2) return 8;
    if (dirty != 1 || marks[0].x || marks[0].w != 64) return 9;
    if (rc != OS32_ERR_IO || a->state != GFX2_AD_LOST || gen == a->gen) return 10;
    for (u32 i = 0; i < sizeof(pixels); i++)
        if (pixels[i] != (i < 128 ? (i & 1 ? 0 : 31) : 0x55)) return 10;

    struct gfx2_surf backing = {.adapter=a->index, .pool=GFX2_POOL_VRAM,
        .fmt=GFX2_FMT_RGB565, .state=GFX2_ST_IDLE, .last_read=1};
    binding->backing = &backing;
    a->state = GFX2_AD_OK;
    binding->generation = gen = a->gen;
    a->fence.issued = 1;
    kmemset(pixels, 0x55, sizeof(pixels));
    rc = issue(a,0);
    if (transfers || rows || dirty || waits != 1 || rc != OS32_ERR_IO ||
        a->state != GFX2_AD_LOST || gen == a->gen) return 15;
    for (u32 i = 0; i < sizeof(pixels); i++) if (pixels[i] != 0x55) return 15;
    binding->backing = NULL;
    waits = 0;

    /* Fresh fence state, with one already failed and one pending dependency. */
    a->state = GFX2_AD_OK;
    binding->generation = gen = a->gen;
    a->fence.issued = 2;
    a->fence.failed_upto = s->last_write = 1;
    if (issue(a,0) != OS32_ERR_STALE || waits || transfers || rows || a->state != GFX2_AD_OK) return 11;
    s->last_write = 2;
    rc = issue(a,0);
    if (transfers || rows || dirty) return 12;
    if (rc != OS32_ERR_IO || waits != 1 || a->state != GFX2_AD_LOST || a->gen == gen) return 11;
    return 0;
}

void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(cases()));
    __builtin_unreachable();
}
