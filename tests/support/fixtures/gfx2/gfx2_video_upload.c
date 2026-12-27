/* D4 §5. Submit USER commands and inspect the mappings, including row padding. */
#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start
#include "video.h"
#include "extended.h"

static GFX2_VideoUpload cmd;
static u8 input[4 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static u32 readable_map;
static u32 hidden, begins, copies, waits, probes;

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
{
    probes++;
    if (readable_map && c->as == &app && (uptr)src >= readable_map &&
        (uptr)src - readable_map < PAGE_SIZE && n <= PAGE_SIZE - ((uptr)src - readable_map)) return 1;
    u32 off = (uptr)src - (uptr)input;
    return c->as == &app && off < sizeof(input) && n <= sizeof(input) - off;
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
    copies++;
    return __real_video_bytes(c, v, write, row, off, buf, len);
}

static int kva(void *ctx, const struct gfx2_surf *s, u8 **va)
{
    if (hidden) return OS32_ERR_NOSYS;
    *va = (u8 *)(uptr)(PHYS + s->gpu_off);
    return 0;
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

struct plane {
    struct gfx2_surf *s;
    u8 *map;
    u32 width;
};

static struct plane dst[2];
static u32 count;

static int issue(struct gfx2_adapter *a, int check, int want, u32 expected_begins)
{
    cmd.check = check;
    begins = copies = probes = 0;
    int rc = gfx2_extended(a->index, a->gen, &cmd.h);
    if ((want || check) && copies) return 5;
    if (want == OS32_ERR_INVAL && probes) return 8;
    if (rc != want) return 2;
    if (begins != expected_begins) return 3;
    int write = !check && !want;
    u32 rows = 0;
    for (u32 i = 0; i < count; i++) {
        const struct plane *p = &dst[i];
        const GFX2_VideoInput *in = &cmd.in[i];
        rows += p->s->h;
        for (u32 j = 0; j < p->s->bytes; j++) {
            u32 y = j / p->s->pitch, x = j % p->s->pitch;
            u8 expected = 0x55;
            if (write && x < p->width)
                expected = *(u8 *)(uptr)(in->base + in->offset + y * in->pitch + x);
            if (p->map[j] != expected) return 4;
        }
    }
    return copies == (write ? rows : 0) ? 0 : 5;
}

static int reject(struct gfx2_adapter *a)
{
    int rc = issue(a, 1, OS32_ERR_INVAL, 0);
    return rc ? rc : issue(a, 0, OS32_ERR_INVAL, 0);
}

static int exercise_upload(struct gfx2_adapter *a, u32 pool, int nv, int unavailable, int fault)
{
    int rc;
    count = nv ? 2 : 1;
    hidden = unavailable && pool == GFX2_POOL_VRAM;
    cmd = (GFX2_VideoUpload){.h={GFX2_EXT_VIDEO_UPLOAD, sizeof(cmd)},
        .f={.fmt=nv ? GFX2_VIDEO_FMT_NV12 : GFX2_VIDEO_FMT_YUY2, .w=5, .h=3}};
    for (u32 i = 0; i < count; i++) {
        u32 sid, va, h = i ? 2 : 3, w = nv && !i ? 5 : 3;
        u32 fmt = !nv ? GFX2_FMT_XRGB8888 : i ? GFX2_FMT_RGB565 : GFX2_FMT_INDEX8;
        if (gfx2_surface_create(a->index, w, h, fmt, pool, GFX2_USE_RENDER2D, &sid)) return 1;
        struct gfx2_surf *s = gfx2_surf_get(sid, app.owner, &rc);
        if (!s) return 1;
        if (pool == GFX2_POOL_GART) {
            if (s->map_as != &app || !s->map_va || s->kva) return 1;
            va = s->map_va;
            if (unavailable) gfx2_map_detach(s);
        } else if (hidden) {
            va = PHYS + s->gpu_off;
        } else if (gfx2_map(s, &app, &va)) return 1;
        u32 width = !nv ? 12 : i ? 6 : 5;
        dst[i] = (struct plane){s, (u8 *)(uptr)va, width};
        kmemset(dst[i].map, 0x55, s->bytes);
        cmd.f.p[i].sid = sid;
        cmd.f.p[i].gen = s->gen;
        /* Separate pages, distinct offsets and pitches, last byte at page end. */
        u32 pitch = width + 4 + i, offset = 1 + 2*i;
        u32 bytes = offset + (h-1)*pitch + width;
        cmd.in[i] = (GFX2_VideoInput){(uptr)input + (1+2*i)*PAGE_SIZE - bytes,
                                      offset, pitch, bytes};
    }
    if (unavailable) {
        if ((rc = issue(a, 1, GFX2_HOW_NOSUPPORT, 0))) return rc;
        if ((rc = issue(a, 0, OS32_ERR_NOSYS, 0))) return rc;
    } else if (fault) {
        u32 gen = a->gen;
        a->fence.issued = 2;
        a->fence.failed_upto = 1;
        dst[1].s->last_write = 1;
        if ((rc = issue(a, 0, OS32_ERR_STALE, 2))) return rc;
        if (waits || a->state != GFX2_AD_OK || gen != a->gen) return 6;
        dst[1].s->last_write = 2;
        if ((rc = issue(a, 0, OS32_ERR_IO, 2))) return rc;
        return waits == 1 && a->state == GFX2_AD_LOST ? 0 : 6;
    } else {
        GFX2_VideoInput *last = &cmd.in[count-1], saved = *last;
        last->bytes--;
        if ((rc = reject(a))) return rc;
        *last = saved;
        last->pitch = dst[count-1].width - 1;
        if ((rc = reject(a))) return rc;
        *last = saved;
        last->base = U32_MAX - saved.bytes + 2;
        if ((rc = reject(a))) return rc;
        *last = saved;
        if (pool == GFX2_POOL_GART) {
            last->base = readable_map = dst[0].s->map_va;
            if ((rc = reject(a))) return rc;
            readable_map = 0;
            *last = saved;
        }
        if ((rc = issue(a, 1, GFX2_HOW_SW, 0))) return rc;
        if ((rc = issue(a, 0, 0, count))) return rc;
    }
    for (u32 i = 0; i < count; i++)
        if (gfx2_surface_free(dst[i].s->sid)) return 7;
    return 0;
}

static int cases(void)
{
    fd = host_call(356, (uptr)"upload", 0);
    if (fd < 0 || host_call(93, fd, PAGES * PAGE_SIZE) ||
        map_pages(PHYS, PAGES * PAGE_SIZE, 0)) return 1;
    if (gfx2_adapter_register(display_provider_for(&v1), GFX2_AF_ACTIVE)) return 1;
    struct gfx2_adapter *a = gfx2_active();
    GfxBackendV2 device = gfx2_v1_shim;
    device.alloc = device.release = surf_ok;
    device.gart_bind = bind;
    device.gart_unbind = unbind;
    device.stop = stop;
    device.kva = kva;
    device.fence_state = state;
    device.fence_wait = timeout;
    a->be = &device;
    a->caps.gart_bytes = PAGES * PAGE_SIZE;
    a->caps.fmt_surface |= (1u << GFX2_FMT_RGB565) | (1u << GFX2_FMT_XRGB8888);
    a->caps.pitch_align = 16;
    a->caps.offset_align = PAGE_SIZE;
    a->vram_phys = PHYS;
    if (gfx2_heap_init(&a->heap, 0, PAGES * PAGE_SIZE)) return 1;
    for (u32 j = 0; j < sizeof(input); j++) input[j] = 0x80 | (j % 127);
    const u32 pools[] = {GFX2_POOL_SYSMEM, GFX2_POOL_VRAM, GFX2_POOL_GART};
    for (u32 i = 0; i < 3; i++) {
        for (int nv = 0; nv <= 1; nv++) {
            int rc = exercise_upload(a, pools[i], nv, 0, 0);
            if (rc) return rc;
        }
        if (i) {
            int rc = exercise_upload(a, pools[i], 0, 1, 0);
            if (rc) return rc;
        }
    }
    return exercise_upload(a, GFX2_POOL_SYSMEM, 1, 0, 1);
}

void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(cases()));
    __builtin_unreachable();
}
