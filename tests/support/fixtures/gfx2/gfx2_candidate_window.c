#include "lease_endpoint.h"
#include "expected_red.h"
#include "sys/dev/video/trident/trident.h"
#include "sys/kern/mm/pgalloc.h"
#include "sys/dev/video/trident/backend_trident.c"
#include "sys/hal/gfx/sync/sync_int.h"

struct gfx2_adapter *gfx2_active(void) { return 0; }

static u8 aperture[32], old_client[] = {0xa6, 0x6a}, new_client[] = {0x59, 0x95};
static struct trident_resources resources;
static GfxBackend backend;
static int height, flip, page;
static const TridentModuleContext context = {
    .backend = &backend, .height = &height, .flip = &flip, .page = &page,
};
const TridentModuleContext *trident_context = &context;
const struct tri_mode tri_modes[TRI_MODE_COUNT] = {{.id = 1}};
static GfxSyncCtx contexts[2], *published;
static u32 binds, unbinds, publishes, last_offset;
static int fault, observation;
int gfx2_head_restore_v1(struct gfx2_adapter *a, u32 head)
{
    observation = 3; /* CLIENT release must never invoke DISPLAY restore. */
    return OS32_ERR_INVAL;
}
static u8 last_pixel, restore_pixel, restore_client;
static u32 restore_offset, restore_pitch, restores, old_token;
static const struct tri_surface old = {.off = 0, .pitch = 4, .bytes = 8, .height = 2, .cpp = 1};
static const struct tri_surface next = {.off = 16, .pitch = 8, .bytes = 16, .height = 2, .cpp = 1};

/* The resource publisher retires the old CLIENT; use the real lease
 * release to observe what is still reachable when restore runs. */
static int configure(const struct tri_mode *mode, u32 off, bool replace)
{
    if (!replace || lease_release(&space, old_token)) return TRI_E_RESOURCE;
    resources.display = next;
    resources.client_surface = next;
    resources.client = new_client;
    ++resources.generation;
    return 0;
}

int trident_restore98(void *opaque)
{
    struct trident_device *d = opaque;
    ++restores;
    restore_offset = d->mode.display.off;
    restore_pitch = d->mode.display.pitch;
    restore_client = d->res->client[0];
    u32 word;
    if (trident_read32(d, TRI_SPACE_LFB, restore_offset + restore_pitch, &word))
        return TRI_E_RESOURCE;
    restore_pixel = word >> 24;
    return 0;
}

int tri_mode_prepare(struct trident_device *d, const struct tri_mode *m, struct tri_mode *out)
{
    *out = *m;
    return 0;
}
int trident_dpms_set(struct trident_device *d, enum trident_dpms state)
{
    return 0;
}
int tri_mode_set(struct trident_device *d, const struct tri_mode *m)
{
    d->mode.selected = *m;
    return 0;
}
int tri_sync(struct trident_device *d) { return 0; }
void trident_draw_drop(struct trident_device *d, bool pull) {}
static int stop_error;
int tri_video_stop(struct trident_device *d, bool release) { return stop_error; }
int tri_vram_free(struct trident_device *d, struct tri_vram_block *b) { return 0; }
int tri_vram_init(struct trident_device *d, const struct tri_mode *m) { return 0; }
static int route_calls;
int trident_route_enable(struct trident_device *d) { ++route_calls; return 0; }
int trident_adjust_frame(struct trident_device *d) { return 0; }
int tri_accel_init(struct trident_device *d, const struct tri_mode *m) { return 0; }
int tri_cursor_init(struct trident_device *d) { return 0; }
int tri_palette_reload(struct trident_device *d) { return 0; }
int trident_video_reset(struct trident_device *d) { return 0; }
int tri_cursor_convert(struct trident_device *d, const struct GfxCursorImage *image) { return TRI_E_STATE; }
int tri_cursor_image(struct trident_device *d, const struct GfxCursorImage *image) { return TRI_E_STATE; }
int tri_cursor_colors(struct trident_device *d, u32 bg, u32 fg) { return TRI_E_STATE; }
int tri_cursor_move(struct trident_device *d, i32 x, i32 y) { return TRI_E_STATE; }
int tri_cursor_show(struct trident_device *d, bool show) { return TRI_E_STATE; }
int tri_copy_direction(struct trident_device *d, int x, int y) { return TRI_E_STATE; }
int tri_copy(struct trident_device *d, const struct tri_surface *src, const struct tri_surface *dst,
             int sx, int sy, int dx, int dy, int w, int h, u8 rop, int transparent, u32 key)
{
    return TRI_E_STATE;
}
int tri_fill(struct trident_device *d, const struct tri_surface *dst,
             int x, int y, int w, int h, u32 color, u8 rop)
{
    return TRI_E_STATE;
}
int serial_gate_active(void) { return 1; }
void serial_puts_polled(const char *s) {}


int trident_read8(struct trident_device *d, enum trident_space s, u32 off, u8 *val)
{
    return TRI_E_INVAL;
}
int trident_port8(struct trident_device *d, u16 port, u8 value) { return TRI_E_INVAL; }
int trident_read32(struct trident_device *d, enum trident_space s, u32 off, u32 *value)
{
    if (s != TRI_SPACE_LFB || off > sizeof(aperture) - 4) return TRI_E_INVAL;
    last_offset = off;
    const volatile u8 *p = d->res->lfb + off;
    *value = p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
    return 0;
}

int gfxsync_bind(const char *key, const GfxSyncTarget *target, GfxSyncCtx **out)
{
    GfxSyncCtx *ctx = &contexts[binds++ % 2];
    *ctx = (GfxSyncCtx){.t = *target, .cfg = {.unit = 1, .read = GFXSYNC_R_DIRECT}};
    if (gfxsync_read_rows(ctx, 3, 1, 1, 1, &last_pixel, 1)) return TRI_E_INVAL;
    if (target->pitch == 8 &&
        (published == ctx || publishes || last_pixel != 0x39 || last_offset != 24))
        observation = 2;
    if (fault) return fault;
    *out = ctx;
    return 0;
}

void gfxsync_unbind(GfxSyncCtx *ctx) { ++unbinds; }
int gfx2_sync_publish(u32 kind, u32 head, GfxSyncCtx *ctx)
{
    if (kind != LEDGER_SF_TRIDENT || head) return TRI_E_INVAL;
    if (ctx) ++publishes;
    published = ctx;
    return 0;
}

static int trial(int fail)
{
    init_record(0, LEDGER_SF_TRIDENT, LEDGER_ROLE_CLIENT, 7);
    struct surface_ref ref = {0, 7};
    struct lease_authority auth = {space.owner, LEDGER_SF_TRIDENT, LEDGER_ROLE_CLIENT};
    struct lease_view view;
    if (lease_acquire(&space, &auth, &ref, 1, LEDGER_PERM_RW, &view) || !ptes[0])
        return 1;
    old_token = view.token;
    aperture[7] = 8;
    aperture[27] = 0x39;
    resources = (struct trident_resources){
        .lfb = aperture, .client = old_client, .client_bytes = sizeof(old_client),
        .mapped_bytes = sizeof(aperture), .decode_bytes = sizeof(aperture), .generation = 7,
        .configure = configure,
    };
    device = (struct trident_device){.res = &resources, .declared_bytes = sizeof(aperture),
        .active = true, .screen_ready = true,
        .mode = {.valid = true, .display = old, .client = old, .generation = 7}};
    modes[0].hw_mode = 1;
    unmaps = binds = unbinds = publishes = restores = 0;
    published = 0;
    fault = observation = 0;
    if (trident_sync_bind(&device) || last_pixel != 8 || last_offset != 4 ||
        !published || published->t.va != aperture) return 1;

    fault = fail;
    publishes = 0;
    int rc = tri_hal_mode(1);
    if (route_calls) return 5;
    if (stop_error) {
        int failed = rc != OS32_ERR_BUSY || binds != 1 || unbinds || restores ||
            !published || published->t.va != aperture || !device.screen_ready ||
            space.leases[0].token != old_token;
        lease_release(&space, old_token);
        return failed ? 4 : 0;
    }
    if (observation || binds != 2 || unbinds != 1) return 2;
    if (!fail) {
        if (rc || restores || publishes != 1 || !published ||
            device.sync_generation != resources.generation ||
            published->t.va != aperture + next.off || published->t.pitch != 8) return 2;
        return 0;
    }
    if (rc != OS32_ERR_IO || device.last_rc != fail || restores != 1 ||
        restore_offset != 16 || restore_pitch != 8 || restore_pixel != 0x39 ||
        restore_client != 0x59 || backend.bb_base != new_client ||
        published || device.sync_ctx || device.sync_generation || publishes ||
        space.leases[0].token || ptes[0] || unmaps != 1 ||
        ledger_surfaces[0].gen != 7 || old_client[0] != 0xa6 || aperture[7] != 8 ||
        lease_release(&space, view.token) != LEASE_INVAL) return 3;
    if (fail == TRI_E_RESOURCE) EXPECTED_RED("K1b Trident failure: restore sees candidate window/CLIENT after old token retirement");
    return 0;
}

void _start(void)
{
    int rc = trial(0);
    if (!rc) rc = trial(TRI_E_RESOURCE);
    if (!rc) rc = trial(TRI_E_BUSY);
    stop_error = TRI_E_TIMEOUT;
    if (!rc) rc = trial(0);
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
