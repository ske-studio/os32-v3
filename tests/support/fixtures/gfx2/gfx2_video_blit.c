/* D4 §5. Observe USER 359 through the actual planner, sampler and fences. */
#define GFX2_EXT_DRAW_FIXTURE
#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start
#include "video.h"
#include "extended.h"

static GFX2_VideoBlit cmd;
static u8 source[] = {81,90,81,240}, pixels[264];
static u32 rows, dirty, fail_at, waits, reads, begins, grant = 1, screen_owner = 1;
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

int gfx2_binding_get(struct gfx2_adapter *a, u32 head, struct gfx2_binding **out)
{
    *out = &a->head[head].binding;
    return (*out)->generation == a->gen ? 0 : OS32_ERR_STALE;
}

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
    reads += !write;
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
    rows = dirty = begins = reads = 0;
    return gfx2_extended(a->index, a->gen, &cmd.h);
}

static int cases(void)
{
    if (gfx2_adapter_register(display_provider_for(&v1), GFX2_AF_ACTIVE)) return 1;
    struct gfx2_adapter *a = gfx2_active();
    GfxBackendV2 device = gfx2_v1_shim;
    device.stop = stop;
    device.fence_state = state;
    device.fence_wait = timeout;
    a->be = &device;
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
    if (issue(a,1) != GFX2_HOW_SW || begins || reads || issue(a,0) || begins != 2) return 1;
    for (u32 i = 0; i < sizeof(pixels); i++)
        if (pixels[i] != (i >= 2 && i < 6 ? (i & 1 ? 0 : 31) : 0x55)) return 2;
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
    if (issue(a,0) || begins || rows || dirty || reads) return 4;

    static const struct native_ops ops = {.rows=put};
    struct gfx2_binding *binding = &a->head[0].binding;
    *binding = (struct gfx2_binding){.alias=d, .generation=a->gen, .ops=&ops,
        .screen={.ctx=pixels, .display_fmt=GFX2_FMT_PLANAR4, .transfer_fmt=GFX2_FMT_INDEX8}};
    d->owner = GFX2_OWNER_SCREEN;
    d->flags = GFX2_SF_ALIAS;
    d->role = GFX2_ROLE_DRAW;
    d->fmt = GFX2_FMT_PLANAR4;
    if (issue(a,0) || begins || rows || dirty || reads) return 4;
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

    /* Fresh fence state, with one already failed and one pending dependency. */
    a->state = GFX2_AD_OK;
    binding->generation = gen = a->gen;
    a->fence.issued = 2;
    a->fence.failed_upto = s->last_write = 1;
    if (issue(a,0) != OS32_ERR_STALE || waits || reads || rows || a->state != GFX2_AD_OK) return 11;
    s->last_write = 2;
    rc = issue(a,0);
    if (reads || rows || dirty) return 12;
    if (rc != OS32_ERR_IO || waits != 1 || a->state != GFX2_AD_LOST || a->gen == gen) return 11;
    return 0;
}

void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(cases()));
    __builtin_unreachable();
}
