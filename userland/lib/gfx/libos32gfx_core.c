#include "os32_gfx2.h"
#include "libos32gfx.h"
#include "libgfx_attach_internal.h"
#include "gfx_direct_internal.h"

KernelAPI *gfx_api;
GFX_Framebuffer gfx_fb;
int gfx_dirty_suppress;
int gfx_packed;
int gfx_ready;
int gfx_direct;
u16 gfx_gen;
int gfx_lost;
const struct gfx_attach_port *gfx_attach_port;
static int gfx_pools_initialized;
static int gfx_stopped;
static int gfx_regen;
static struct gfx_attach_ref gfx_ref;
static struct gfx_attach_view gfx_view;

/* Generated v70 value ABI; these ports own no kernel aliases. */
static int kapi_query(u32 role, struct gfx_attach_desc *out)
{
    OS32_SurfaceQueryResult q;
    const OS32_SurfaceDesc *d;
    u32 i;
    int rc = gfx_api->surface_query(role, &q);
    if (rc) return rc;
    if (q.count != 1 || q.desc[0].role != role) return OS32_ERR_INVAL;
    d = &q.desc[0];
    out->ref = (struct gfx_attach_ref){d->ref.sid, d->ref.generation};
    out->format = d->format; out->width = d->width; out->height = d->height;
    out->pitch = d->pitch; out->planes = d->planes; out->bytes = d->bytes;
    for (i = 0; i < 4; i++) out->plane_offset[i] = d->plane_offset[i];
    return 0;
}

static int kapi_lease(u32 role, u32 access, const struct gfx_attach_ref *ref,
                      struct gfx_attach_view *out)
{
    OS32_SurfaceRef r = {ref->sid, ref->generation};
    OS32_LeaseView v;
    u32 i;
    int rc = gfx_api->surface_lease(role, &r, access, &v);
    if (rc) return rc;
    out->token = v.token; out->base = v.base; out->bytes = v.bytes;
    for (i = 0; i < 4; i++) out->planes[i] = v.planes[i];
    return 0;
}

static int client_query(struct gfx_attach_desc *out)
{ return kapi_query(OS32_SURFACE_CLIENT, out); }
static int client_lease(const struct gfx_attach_ref *ref, struct gfx_attach_view *out)
{ return kapi_lease(OS32_SURFACE_CLIENT, OS32_SURFACE_RW, ref, out); }
static int kapi_unlease(u32 token)
{ return gfx_api->surface_unlease(token); }
static const struct gfx_attach_port gfx_kapi_port = {client_query, client_lease, kapi_unlease};

static void bind_ports(void)
{
    if (gfx_api && gfx_api->version >= 70) {
        gfx_attach_port = &gfx_kapi_port;
    }
}

static unsigned int gfx_cpl(void)
{
#if defined(OS32_CRT_RESIDENT) && defined(OS32_GFX_PACKED_ONLY)
    return 0;
#else
    unsigned short cs;
    __asm__ volatile("mov %%cs,%0" : "=r"(cs));
    return cs & 3U;
#endif
}

/* The resident launch path must keep its current access on failed release. */
int libos32gfx_suspend(void)
{
    int rc = gfx_flush();
    if (rc) return rc;
    if (gfx_view.token) {
        rc = gfx_attach_port->unlease(gfx_view.token);
        if (rc) return rc;
        gfx_view.token = 0;
    }
    libos32gfx_detach();
    return 0;
}

int libos32gfx_active_adapter(void)
{
    GFX2_AdapterInfo info;
    int n = gfx_api->gfx2_adapter_count();
    for (int i = 0; i < n; ++i)
        if (!gfx_api->gfx2_adapter_info(i, &info) && (info.flags & GFX2_AF_ACTIVE)) return i;
    return OS32_ERR_NOSYS;
}

void libos32gfx_detach(void)
{
    u32 token = gfx_view.token;
    if (gfx_direct) (void)gfx_flush();
    gfx_cmd_drop();
    gfx_direct = 0;
    gfx_gen = 0;
    gfx_ready = 0;
    gfx_fb = (GFX_Framebuffer){0};
    gfx_packed = 0;
    gfx_ref = (struct gfx_attach_ref){0};
    gfx_view = (struct gfx_attach_view){0};
    /* A revoked token returns INVAL; never restore its old pointer. */
    if (token && gfx_attach_port) (void)gfx_attach_port->unlease(token);
}

static int gfx_refresh(void)
{
    struct gfx_attach_desc desc = {0};
    struct gfx_attach_view view = {0};
    GFX_Framebuffer fb = {0};
    GFX_ScreenInfo si = {0};
    int rc;
    u32 i;
    if (!gfx_api) goto invalid;
    if (gfx_api->version >= 83) {
        gfx_api->gfx_screen_info(&si);
        if (si.flags & GFX_CAP_DIRECT) {
            if (!si.reserved[0] || si.width <= 0 || si.height <= 0 ||
                si.format != GFX_FMT_PACKED8) goto invalid;
            libos32gfx_detach();
            gfx_fb.width = si.width; gfx_fb.height = si.height;
            gfx_fb.pitch = si.width;
            gfx_packed = 1;
            gfx_direct = 1;
            gfx_gen = si.reserved[0];
            gfx_ready = 1;
            return 0;
        }
    }
    /* CPL0 (including gshell) bypasses USER query authorization.
     * A NULL port is only the pre-v70 compatibility path. */
    if (gfx_cpl() == 0 || !gfx_attach_port) {
        gfx_api->gfx_get_framebuffer(&fb);
        if (!fb.planes[0] || fb.width <= 0 || fb.height <= 0 || fb.pitch <= 0)
            goto invalid;
        gfx_fb = fb;
        gfx_packed = fb.planes[1] == (u8 *)0;
        if (!gfx_packed && gfx_api->version >= 40) {
            gfx_api->gfx_screen_info(&si);
            if (si.format == GFX_FMT_PACKED8) gfx_packed = 1;
        }
#ifdef OS32_GFX_PACKED_ONLY
        if (!gfx_packed) goto invalid;
#endif
        gfx_ready = 1;
        return 0;
    }
    rc = gfx_attach_port->query(&desc);
    if (rc) goto fail;
    if (gfx_ready && gfx_view.token && gfx_ref.sid == desc.ref.sid &&
        gfx_ref.generation == desc.ref.generation) return 0;
    libos32gfx_detach();
    if (!desc.ref.generation || !desc.width || !desc.height || !desc.pitch ||
        desc.width > 0x7fffffffU || desc.height > 0x7fffffffU ||
        desc.pitch > 0x7fffffffU || desc.height > desc.bytes / desc.pitch ||
        !((desc.format == GFX_FMT_PLANAR4 && desc.planes == 4) ||
          (desc.format == GFX_FMT_PACKED8 && desc.planes == 1))) goto invalid;
    rc = gfx_attach_port->lease(&desc.ref, &view);
    if (rc) goto fail;
    /* Keep ownership before validating the result, so partial failure rolls
     * back the acquired token as well as clearing all drawing state. */
    gfx_view = view;
    if (!view.token || !view.base || view.bytes != desc.bytes ||
        view.bytes > ~view.base) goto invalid;
    for (i = 0; i < 4; i++) {
        if (i < desc.planes) {
            if (desc.plane_offset[i] > desc.bytes ||
                desc.pitch * desc.height > desc.bytes - desc.plane_offset[i] ||
                view.planes[i] != view.base + desc.plane_offset[i]) goto invalid;
            fb.planes[i] = (u8 *)view.planes[i];
        } else if (view.planes[i]) goto invalid;
    }
    /* query describes storage. Existing screen_info supplies visible height
     * (200 vs registered 400); only reacquisition needs this additional call.
     * The unchanged-generation check above performs just one query. */
    gfx_api->gfx_screen_info(&si);
    if (si.width != (int)desc.width || si.height <= 0 ||
        (u32)si.height > desc.height || si.format != (int)desc.format) goto invalid;
    fb.width = desc.width; fb.height = si.height; fb.pitch = desc.pitch;
    gfx_ref = desc.ref;
    gfx_fb = fb;
    gfx_packed = desc.format == GFX_FMT_PACKED8;
    gfx_ready = 1;
    return 0;
invalid:
    rc = OS32_ERR_INVAL;
fail:
    libos32gfx_detach();
    return rc;
}

int libos32gfx_attach_checked(void)
{
    int rc;
    gfx_stopped = 0;
    bind_ports();
    rc = gfx_refresh();
    /* Pools do not depend on a framebuffer. Initialize even after FULL so
     * check/present can recover, but never reset live objects on reattach. */
    if (gfx_api && !gfx_pools_initialized) {
        gfx_surface_init();
        gfx_sprite_init();
        gfx_pools_initialized = 1;
    }
    /* One observation per explicit attach, never per primitive/check. Use
     * serial only: console output here would itself draw into CLIENT. */
    if (gfx_api && gfx_api->serial_puts) {
        char msg[] = "[libos32gfx] attach rc=00000000 ready=0\n";
        const char hex[] = "0123456789abcdef";
        for (u32 i = 0; i < 8; ++i)
            msg[sizeof("[libos32gfx] attach rc=") - 1 + i] =
                hex[((u32)rc >> (28 - i * 4)) & 15];
        msg[sizeof(msg) - 3] = gfx_ready ? '1' : '0';
        gfx_api->serial_puts(msg);
    }
    return rc;
}

int libos32gfx_check(void)
{
    GFX_ScreenInfo si = {0};
    int want, rc, old_direct;
    u16 old_gen;
    if (gfx_stopped || !gfx_api) return OS32_ERR_INVAL;
    if (gfx_direct) (void)gfx_flush();
    if (gfx_api->version >= 83) gfx_api->gfx_screen_info(&si);
    want = !!(si.flags & GFX_CAP_DIRECT);
    if (gfx_ready && !gfx_lost && want == gfx_direct &&
        (!want || si.reserved[0] == gfx_gen)) {
        if (gfx_cpl() == 0 || !gfx_attach_port || want) return 0;
        return gfx_refresh();
    }
    old_direct = gfx_direct;
    old_gen = gfx_gen;
    if (gfx_lost) gfx_regen = 1;
    gfx_cmd_drop();
    libos32gfx_detach();
    gfx_lost = 0;
    rc = gfx_refresh();
    if (!rc && (old_direct != gfx_direct || (gfx_direct && old_gen != gfx_gen)))
        gfx_regen = 1;
    return rc;
}

void libos32gfx_attach(KernelAPI *api)
{
    gfx_api = api;
    (void)libos32gfx_attach_checked();
}

void libos32gfx_init(KernelAPI *api)
{
    gfx_api = api;
    gfx_api->gfx_init();
    (void)libos32gfx_attach_checked();
}

void libos32gfx_shutdown(void)
{
    gfx_stopped = 1;
    libos32gfx_detach();
    if (gfx_api) gfx_api->gfx_shutdown();
}

void gfx_present(void)
{
    if (libos32gfx_check() || !gfx_ready) return;
    gfx_api->gfx_add_dirty_rect(0, 0, gfx_fb.width, gfx_fb.height);
}

int libos32gfx_getchar(void)
{
    int key;
    if (gfx_direct) (void)gfx_flush();
    key = gfx_api->kbd_getchar();
    (void)libos32gfx_check();
    return key;
}

int libos32gfx_trygetchar(void)
{
    int key;
    if (gfx_direct) (void)gfx_flush();
    key = gfx_api->kbd_trygetchar();
    /* Empty polling does not park. Match Rust's input return gate. */
    if (key >= 0) (void)libos32gfx_check();
    return key;
}

void libos32gfx_yield(void)
{
    if (gfx_direct) (void)gfx_flush();
    gfx_api->sys_yield();
    (void)libos32gfx_check();
}

void libos32gfx_halt(void)
{
    if (gfx_direct) (void)gfx_flush();
    gfx_api->sys_halt();
    (void)libos32gfx_check();
}

int libos32gfx_take_regen(void)
{
    int regen = gfx_regen;
    gfx_regen = 0;
    return regen;
}
