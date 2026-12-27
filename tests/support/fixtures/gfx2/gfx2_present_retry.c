#include "layer_private.h"
#include "gfx2_int.h"
#include "display_provider.h"
void gfx2_scan_ref_put(struct gfx2_surf *s) { __builtin_trap(); }
void gfx2_scan_ref_swap(struct gfx2_adapter *a, u32 head, struct gfx2_surf *s) { __builtin_trap(); }
void gfx2_dirty_mark(void *ctx, const struct gfx2_rect *r) { __builtin_trap(); }
void gfx_policy_scan_changed(void) { __builtin_trap(); }

struct gfx2_surf gfx2_surfs[GFX2_MAX_SURFACES];
static struct gfx2_adapter adapter;
const GfxBackendV2 gfx2_lost_be;
static unsigned lost;
void gfx2_adapter_lost(struct gfx2_adapter *a, int held) { lost++; }
static u8 screen[32 * 32], pixels[32 * 32];
static unsigned calls, palette_calls;
static int fail, palette_rc;
static struct gfx2_rect sent;

int appslot_gui_present_ok(void) { return 1; }
struct gfx2_adapter *gfx2_adapter_get(u32 id) { return id ? NULL : &adapter; }
int gfx2_caller_get(struct gfx2_caller *c) { c->app_id = 1; return 0; }
i32 gfx_screen_owner(void) { return 1; }

int gfx2_sync_get(const struct gfx2_adapter *a, u32 head, GfxSyncCtx **ctx, u32 *mode)
{
    *ctx = (GfxSyncCtx *)1;
    *mode = GFXSYNC_SHADOW;
    return 0;
}

int gfxsync_write_rows(GfxSyncCtx *ctx, u32 x, u32 y, u32 w, u32 h,
                       const u8 *src, u32 pitch)
{
    calls++;
    sent = (struct gfx2_rect){x, y, w, h};
    if (fail) return OS32_ERR_IO;
    for (u32 j = 0; j < h; j++)
        for (u32 i = 0; i < w; i++)
            screen[(y+j)*32+x+i] = src[j*pitch+i];
    return 0;
}

static int palette(void *ctx, u32 first, u32 count, const u32 *rgb)
{
    palette_calls++;
    return palette_rc;
}

static int head_attached, apply_rc;
static unsigned apply_calls;
static u32 received[3];
static void *received_provider;

static int head_info(void *ctx, u32 head, GFX2_HeadInfo *out)
{
    *out = (GFX2_HeadInfo){ .attached = head_attached };
    return 0;
}

static int apply_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    apply_calls++;
    received_provider = provider;
    if (first != 20 || count != 3) return OS32_ERR_INVAL;
    for (u32 i = 0; i < count; i++) received[i] = rgb[i];
    return apply_rc;
}

static int palette_contract(void)
{
    static const struct gfx_provider provider = { .apply_palette = apply_palette };
    GfxMode mode = { .format = GFX2_FMT_INDEX8, .dac_bits = 6 };
    GfxBackend v1 = { .selected_mode = &mode, .native_provider = &mode };
    const struct gfx_provider legacy_provider = { .v1 = &v1 };
    const u32 input[] = {0x000103, 0x7f80fe, 0xff0000};
    const u32 expected[] = {0x000004, 0x7d82ff, 0xff0000};
    const u32 black[3] = {0};
    adapter.v1 = &v1;
    adapter.provider = &provider;
    if (gfx2_palette(0, 20, 3, input) != OS32_ERR_NOSYS || apply_calls || palette_calls) return 6;
    adapter.provider = &legacy_provider;
    if (gfx2_palette(0, 20, 3, input) || palette_calls != 1 || apply_calls) return 6;
    adapter.provider = NULL;
    if (gfx2_palette(0, 20, 3, input) || palette_calls != 2 || apply_calls) return 6;

    palette_rc = OS32_ERR_BUSY;
    if (gfx2_palette(0, 20, 3, black) != OS32_ERR_BUSY || lost) return 6;
    for (unsigned i = 0; i < 3; i++) if (gfx2_pal[20+i] != input[i]) return 6;
    palette_rc = OS32_ERR_IO;
    if (gfx2_palette(0, 20, 3, black) != OS32_ERR_IO || lost != 1) return 6;
    for (unsigned i = 0; i < 3; i++) if (gfx2_pal[20+i] != input[i]) return 6;
    lost = 0;
    palette_rc = 0;
    adapter.provider = &provider;
    head_attached = 1;
    if (gfx2_palette(0, 20, 3, input) || apply_calls != 1 || received_provider != &mode) return 6;
    for (unsigned i = 0; i < 3; i++)
        if (received[i] != expected[i] || gfx2_pal[20+i] != expected[i]) return 6;
    apply_rc = OS32_ERR_BUSY;
    if (gfx2_palette(0, 20, 3, black) != OS32_ERR_BUSY || lost) return 6;
    for (unsigned i = 0; i < 3; i++) if (gfx2_pal[20+i] != expected[i]) return 6;
    apply_rc = OS32_ERR_IO;
    if (gfx2_palette(0, 20, 3, black) != OS32_ERR_IO || lost != 1) return 6;
    for (unsigned i = 0; i < 3; i++) if (gfx2_pal[20+i] != expected[i]) return 6;
    apply_rc = 0;
    mode.dac_bits = 8;
    if (gfx2_palette(0, 20, 3, input) || apply_calls != 4 || palette_calls != 4) return 6;
    for (unsigned i = 0; i < 3; i++)
        if (received[i] != input[i] || gfx2_pal[20+i] != input[i]) return 6;
    return 0;
}

static int partial(int center)
{
    struct gfx2_surf *s = gfx2_surfs;
    int w = center ? 3 : 5, h = center ? 1 : 6;
    int cut_h = center ? 1 : 2;
    s->dirty = (struct gfx2_rect){2, 3, w, h};
    calls = 0;
    for (unsigned i = 0; i < sizeof(screen); i++) screen[i] = 0;
    if (gfx2_present(0, 0, center ? 3 : 2, 3, center ? 1 : w, cut_h)) return 1;
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            int hit = y >= 3 && y < 3 + cut_h &&
                      (center ? x == 3 : x >= 2 && x < 2 + w);
            if (screen[y*32+x] != (hit ? pixels[y*32+x] : 0)) return 1;
        }
    if (gfx2_present(0, 0, 0, 0, 32, 32) || calls != 2 ||
        sent.x != 2 || sent.y != (center ? 3 : 5) ||
        sent.w != w || sent.h != (center ? 1 : 4)) return 1;
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            int hit = x >= 2 && x < 2+w && y >= 3 && y < 3+h;
            if (screen[y*32+x] != (hit ? pixels[y*32+x] : 0)) return 1;
        }
    return gfx2_present(0, 0, 0, 0, 32, 32) || calls != 2;
}

static int run(void)
{
    static const GfxBackendV2 be = { .palette = palette, .enum_head = head_info };
    struct gfx2_surf *s = gfx2_surfs;
    u32 rgb[7] = {1};
    adapter.be = &be;
    adapter.heads = 1;
    adapter.flags = GFX2_AF_ACTIVE;
    s->state = GFX2_ST_IDLE;
    s->flags = GFX2_SF_ALIAS;
    s->role = GFX2_ROLE_DISPLAY;
    s->w = s->h = s->pitch = 32;
    s->fmt = GFX2_FMT_INDEX8;
    s->kva = pixels;
    for (unsigned i = 0; i < sizeof(pixels); i++) pixels[i] = i % 251 + 1;
    if (gfx2_palette(0,250,7,rgb) != OS32_ERR_INVAL ||
        gfx2_palette(0,0,0,rgb) != OS32_ERR_INVAL ||
        gfx2_palette(0,0,1,NULL) != OS32_ERR_INVAL || palette_calls) return 1;
    s->dirty = (struct gfx2_rect){2,3,5,6};
    fail = 1;
    if (gfx2_present(0,0,0,0,32,32) != OS32_ERR_IO) return 2;
    fail = 0;
    if (gfx2_present(0,0,0,0,32,32) || calls != 2 ||
        sent.x != 2 || sent.y != 3 || sent.w != 5 || sent.h != 6) return 2;
    int middle = partial(1), rows = partial(0);
    return middle && rows ? 3 : middle ? 4 : rows ? 5 : palette_contract();
}

void _start(void)
{
    __asm__ volatile("int $0x80" : : "a"(1), "b"(run()));
    __builtin_unreachable();
}

/* No bound head in this model. */
struct layer_head;
int layer_present(struct layer_head *h, const GXRect *r)
{
    __builtin_trap();
}

int gfx2_layer_recolor(struct gfx2_adapter *a, u32 first, u32 count, const u32 *effective)
{
    return 0; /* No native binding in this fixture. */
}
