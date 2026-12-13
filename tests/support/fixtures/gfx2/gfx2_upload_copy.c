/* D4 §5. USER and WM upload into a live SYSMEM plane after snapshot. */
#include "types.h"
static unsigned int irq_save(void) { return 0; }
static void irq_restore(unsigned int f) {}
static void _stop(void) { __builtin_trap(); }
#define IO_H
#include "sys/kern/mm/pgalloc.c"
#include "pgalloc_host_fixture.h"
int paging_boot_context(void) { return 1; }

#define GFX2_REAL_PGALLOC
#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start
#include "video.h"
#include "extended.h"

static u8 command[97] __attribute__((aligned(4)));
static u8 pixels[10] __attribute__((aligned(4))) = {0,1,2,3,0xfe,0,5,6,7,0xfd};
static u32 origin, available, readable, begins, probes;

int __wrap_caller_access_get_user(struct caller_access *out)
{
    *out = (struct caller_access){.origin=CALLER_USER, .owner=app.owner, .as=&app, .app_id=1};
    return 1;
}

int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 len)
{
    if (c->origin != origin || c->owner != app.owner || src != command + 1 || len > available)
        return 0;
    kmemcpy(dst, src, len);
    return 1;
}

int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{
    probes++;
    u32 off = (uptr)src - (uptr)pixels;
    return c->origin == origin && c->owner == app.owner &&
           (off == 1 || off == 6) && len == 4 && off + len <= readable;
}

int __real_video_begin(struct gfx2_surf *, u32);
int __wrap_video_begin(struct gfx2_surf *s, u32 access)
{
    begins++;
    return __real_video_begin(s, access);
}

static int cases(void)
{
    u32 owner, sid;
    host_pool_boot((MEM_PHYS_EXEC_FLOOR + 5 * PAGE_SIZE) / 1024);
    if (!ledger_owner_new(LEDGER_KIND_AS, 1, "upload", &owner)) return 1;
    app.owner = owner;
    if (gfx2_adapter_register(display_provider_for(&v1), GFX2_AF_ACTIVE)) return 1;
    struct gfx2_adapter *a = gfx2_active();
    fd = host_call(356, (uptr)"upload", 0);
    if (fd < 0 || host_call(93, fd, PAGES * PAGE_SIZE) ||
        map_pages(MEM_PHYS_EXEC_FLOOR, 5 * PAGE_SIZE, 0)) return 1;
    if (gfx2_surface_create(a->index, 1, 2, GFX2_FMT_XRGB8888, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &sid)) return 1;
    int rc;
    struct gfx2_surf *s = gfx2_surf_get(sid, owner, &rc);
    if (!s) return 1;
    const struct gfx2_ext_caller wm = {.access={.origin=CALLER_TRUSTED, .owner=owner}};
    const GFX2_ExtHeader *h = (const void *)(command + 1);
    GFX2_VideoUpload u = {.h={3,96}, .f={.fmt=GFX2_VIDEO_FMT_YUY2, .w=2, .h=2,
                                         .p={{sid,s->gen}}}};
    for (origin = 0; origin <= 1; origin++) {
        kmemset(s->kva, 17, s->bytes);
        struct video_read_view snap;
        if (video_snapshot(a->index, a->gen, &wm.access, &u.f, LEDGER_OWNER_KERNEL, &snap)) return 1;
        for (int check = 0; check <= 1; check++) {
            kmemset(s->kva, 17, s->bytes);
            u.check = check;
            for (int i = 0; i <= 6; i++) {
                u.h.bytes = i == 0 ? 8 : i == 1 ? 95 : 96;
                available = i == 2 ? 95 : 96;
                readable = i == 5 ? 9 : 10;
                u.in[0] = (GFX2_VideoInput){(uptr)pixels, 1, i == 3 ? 3 : 5, i == 4 ? 9 : 10};
                kmemcpy(command + 1, &u, sizeof(u));
                begins = probes = 0;
                rc = origin == CALLER_USER ? gfx2_extended(a->index, a->gen, h)
                    : gfx2_extended_for(&wm, a->index, a->gen, h);
                if ((i == 3 || i == 4) && probes) return 6;
                int write = i == 6 && !check;
                for (u32 j = 0; j < 8; j++) {
                    if (s->kva[j / 4 * s->pitch + j % 4] != (write ? pixels[1+j+j/4] : 17)) return 3;
                    if (snap.snapshot[0][j] != 17) return 4;
                }
                if (begins != (u32)write) return 2;
                int want = i < 6 ? OS32_ERR_INVAL : check ? (int)GFX2_HOW_SW : 0;
                if (rc != want) return 5;
            }
        }
        if (video_drop_snapshot(&snap)) return 1;
    }
    return 0;
}

void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(cases()));
    __builtin_unreachable();
}
