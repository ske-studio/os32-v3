/* hal-emu: NP21/W の仮想画面装置。640x480 の 256 色。
 * 面は全部、物理連続の主記憶に置き、塗りと転送だけを装置に頼む。 */
#include "hal_emu.h"
#include "kdebug_measure.h"
#include "io.h"
#include "kstring.h"
#include "memmap.h"
#include "paging.h"
#include "pgalloc.h"
#include "os32_kapi_shared.h"
#include "sys/dev/char/np2sysp.h"
#include "sys/hal/gfx/gfx_internal.h"
#include "sys/hal/gfx/palette.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"

#define HE_WIDTH  640
#define HE_HEIGHT 480
#define HE_PITCH  HE_WIDTH
#define HE_BYTES  (HE_PITCH * HE_HEIGHT)
#define HE_PAGES  ((HE_BYTES + PAGE_SIZE - 1) / PAGE_SIZE)
#define HE_COLORS 256

static u32 client, display;   /* 面の物理番地 */
static bool shown, failed;
static u32 colors[HE_COLORS];

static int submit(struct he_cmd c)
{
    static struct he_cmd cmd __attribute__((aligned(64)));
    c.magic = HE_ID;
    c.fmt = HE_INDEX8;
    cmd = c;
    /* 装置は主記憶を直に読み書きする。 */
    __asm__ volatile("" : : : "memory");
    outpd(HE_PORT, V2P(&cmd));
    __asm__ volatile("" : : : "memory");
    KDEBUG_ACCOUNT(gfx_counters.hw_ops++);
    KDEBUG_ACCOUNT(gfx_counters.io_accesses += 2);
    switch (inpd(HE_STATUS)) {
    case HE_OK: return 0;
    case HE_UNSUPPORTED: return OS32_ERR_NOSYS;
    case HE_BUSY: return OS32_ERR_BUSY;
    default: return OS32_ERR_IO;
    }
}

static u32 at(u32 base, int x, int y) { return base + y * HE_PITCH + x; }

static int fill(u32 dst, int w, int h, u32 color)
{
    return submit((struct he_cmd){.op = HE_FILL, .dst = dst, .dp = HE_PITCH,
                                  .w = w, .h = h, .fg = color});
}

static int copy(u32 dst, u32 src, int w, int h)
{
    return submit((struct he_cmd){.op = HE_COPY, .dst = dst, .dp = HE_PITCH,
                                  .w = w, .h = h, .src = src, .sp = HE_PITCH});
}

static int load_palette(u32 first, u32 count)
{
    return submit((struct he_cmd){.op = HE_PALETTE, .src = V2P(colors + first),
                                  .w = count, .arg = first});
}

/* ---- 起動の時 ---- */
int __attribute__((cold)) hal_emu_detect(void)
{
    return np2_detect() && inpd(HE_PORT) == HE_ID &&
           (inpd(HE_CAPS) & HE_CAP_NEED) == HE_CAP_NEED;
}

static u32 __attribute__((cold)) reserve(u32 owner, u32 role)
{
    struct ledger_surface sf = {
        .npages = HE_PAGES, .width = HE_WIDTH, .height = HE_HEIGHT, .pitch = HE_PITCH,
        .owner = owner, .backing = LEDGER_SB_RAM, .backend = LEDGER_SF_HAL_EMU, .role = role,
        .format = GFX_BB_PACKED8, .planes = 1, .cache = LEDGER_CACHE_WB,
        .perm_max = LEDGER_PERM_RW
    };
    if (!pgalloc_alloc_n_owner(owner, HE_PAGES, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &sf.first)) return 0;
    kmemset(P2V(sf.first * PAGE_SIZE), 0, HE_PAGES * PAGE_SIZE);
    if (ledger_surface_create(&sf, 0)) return sf.first * PAGE_SIZE;
    (void)pgalloc_free_n_owner(owner, sf.first, HE_PAGES);
    return 0;
}

int __attribute__((cold)) hal_emu_boot_reserve(void)
{
    client = reserve(LEDGER_OWNER_BOOT, LEDGER_ROLE_CLIENT);
    display = client ? reserve(LEDGER_OWNER_KERNEL, LEDGER_ROLE_DISPLAY) : 0;
    if (client && !display)
        (void)ledger_surface_release(ledger_surface_find(LEDGER_SF_HAL_EMU, LEDGER_ROLE_CLIENT) -
                                     ledger_surfaces);
    return display != 0;
}

/* ---- 共通の入口 ---- */
static int probe(void) { return display && !failed; }

static void enter(void)
{
    if (shown) return;
    shown = !submit((struct he_cmd){.op = HE_MODE, .dst = display, .dp = HE_PITCH,
                                    .w = HE_WIDTH, .h = HE_HEIGHT});
}

/* 装置を外すと、エミュレータが PC-98 の画面を出し直す。 */
static void leave(void)
{
    if (shown) (void)submit((struct he_cmd){.op = HE_DISABLE});
    shown = false;
}

static int child_defaults(void)
{
    for (u32 i = 0; i < HE_COLORS; ++i) colors[i] = gfx_palette_default256(i);
    int rc = fill(client, HE_WIDTH, HE_HEIGHT, 0);
    if (!rc) rc = fill(display, HE_WIDTH, HE_HEIGHT, 0);
    if (!rc) rc = load_palette(0, HE_COLORS);
    if (!rc) gfx2_pal_set(0, HE_COLORS, colors);
    return rc;
}

static void init(void)
{
    if (!child_defaults()) enter();
    if (!shown) { failed = true; return; }
    gfx_current_height = HE_HEIGHT;
    gfx_flip_enabled = 0;
    gfx_display_page = 0;
}

static int query(GFX_ScreenInfo *info)
{
    if (!info) return OS32_ERR_INVAL;
    *info = (GFX_ScreenInfo){
        .width = HE_WIDTH, .height = HE_HEIGHT, .bpp = 8, .format = GFX_FMT_PACKED8,
        .flags = GFX_CAP_HW_FILL | GFX_CAP_HW_BLT, .lease_first = 16, .lease_count = 240
    };
    return 0;
}

static int present_rect(int x, int y, int w, int h)
{
    if (!shown) return OS32_ERR_STALE;
    if (!gfx_clip_screen(&x, &y, &w, &h, HE_WIDTH, HE_HEIGHT)) return OS32_ERR_INVAL;
    KDEBUG_ACCOUNT(gfx_counters.commits++);
    return copy(at(display, x, y), at(client, x, y), w, h);
}

/* 輝度は 4 bit で来る。 */
static void set_palette(int first, int count, const u8 *rgb)
{
    if (!shown || !rgb || first < 0 || count <= 0 || first >= HE_COLORS) return;
    if (count > HE_COLORS - first) count = HE_COLORS - first;
    for (int i = 0; i < count; ++i, rgb += GFX_RGB_COMPONENTS) {
        u32 r = rgb[GFX_RGB_R] & GFX_PALETTE_COMPONENT_MASK;
        u32 g = rgb[GFX_RGB_G] & GFX_PALETTE_COMPONENT_MASK;
        u32 b = rgb[GFX_RGB_B] & GFX_PALETTE_COMPONENT_MASK;
        colors[first + i] = (r << 16 | g << 8 | b) * GFX_PALETTE_COMPONENT_SCALE;
        if (first + i < 16) palette_shadow_set(first + i, r, g, b);
    }
    (void)load_palette(first, count);
}

static int fill_rect(int x, int y, int w, int h, u8 color)
{
    if (!shown) return OS32_ERR_NOSYS;
    if (!gfx_clip_screen(&x, &y, &w, &h, HE_WIDTH, HE_HEIGHT)) return 0;
    return fill(at(client, x, y), w, h, color);
}

static int blit(int dx, int dy, int sx, int sy, int w, int h)
{
    if (!shown) return OS32_ERR_NOSYS;
    if (dx < 0 || dy < 0 || sx < 0 || sy < 0) return OS32_ERR_INVAL;
    int right = dx > sx ? dx : sx, bottom = dy > sy ? dy : sy;
    if (w > HE_WIDTH - right) w = HE_WIDTH - right;
    if (h > HE_HEIGHT - bottom) h = HE_HEIGHT - bottom;
    if (w <= 0 || h <= 0) return 0;
    return copy(at(client, dx, dy), at(client, sx, sy), w, h);
}

/* ---- HAL v2 の描画面 (ctx = 面の先頭) ---- */
static int native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    return OS32_ERR_INVAL;
}

static int bind_screen(void *provider, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    u32 pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, HE_PAGES, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_limit_pfn(), 0, &pfn)) return OS32_ERR_NOSPC;
    u8 *pixels = P2V(pfn * PAGE_SIZE);
    kmemset(pixels, 0, HE_BYTES);
    *out = (struct native_screen){
        .draw = {.w = m->w, .h = m->h, .fmt = m->fmt, .pool = GFX2_POOL_SYSMEM,
                 .pitch = HE_PITCH, .bytes = HE_BYTES, .kva = pixels},
        .display_fmt = m->fmt, .transfer_fmt = m->fmt, .ctx = pixels
    };
    return 0;
}

static void draw_release(void *pixels)
{
    pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, V2P(pixels) / PAGE_SIZE, HE_PAGES);
}

static int check_native(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    const GFX2_Op *op = ex->op;
    *how = GFX2_HOW_NOSUPPORT;
    if (!ex->dst || ex->dst->role != GFX2_ROLE_DRAW || ex->pat || (op->flags & ~GFX2_F_CLIP))
        return 0;
    if (op->op == GFX2_OP_FILL && op->rop == GFX2_ROP_PATCOPY) {
        if (op->fg.v >= HE_COLORS) return OS32_ERR_INVAL;
        *how = GFX2_HOW_HW;
    } else if (op->op == GFX2_OP_COPY && op->rop == GFX2_ROP_SRCCOPY && ex->src == ex->dst)
        *how = GFX2_HOW_HW;
    return 0;
}

static int run_native(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed)
{
    const struct gfx2_rect *r = &ex->clip;
    const GFX2_Op *op = ex->op;
    if (r->w <= 0 || r->h <= 0) return 0;
    u32 base = V2P(ctx), dst = at(base, r->x, r->y);
    int rc = op->op == GFX2_OP_FILL ? fill(dst, r->w, r->h, op->fg.v) :
             copy(dst, at(base, op->sx + r->x - op->dx, op->sy + r->y - op->dy), r->w, r->h);
    if (!rc) changed->rect(changed->ctx, r);
    return rc;
}

static int rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    u8 *line = (u8 *)ctx + r->y * HE_PITCH + r->x;
    for (int j = 0; j < r->h; ++j, line += HE_PITCH, p += pitch) {
        if (write) kmemcpy(line, p, r->w);
        else kmemcpy(p, line, r->w);
    }
    return 0;
}

static int present(void *ctx, const struct gfx2_rect *r)
{
    return copy(at(display, r->x, r->y), at(V2P(ctx), r->x, r->y), r->w, r->h);
}

static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    kmemcpy(P2V(at(display, x, y)), in, n);
    return 0;
}

static int palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    kmemcpy(colors + first, rgb, count * sizeof(*rgb));
    return load_palette(first, count);
}

static const struct native_ops native = {
    .native_mode = native_mode, .bind_screen = bind_screen, .check_native = check_native,
    .run_native = run_native, .rows = rows, .present = present,
    .front_row = front_row, .palette = palette
};

static const GfxMode modes[] = {
    {HE_WIDTH, HE_HEIGHT, GFX_FMT_PACKED8, 8, 0, 0, HE_PITCH}
};

GfxBackend gfx_backend_hal_emu = {
    .name = "hal-emu", .probe = probe, .init = init, .query = query, .shutdown = leave,
    .present_rect = present_rect, .set_palette = set_palette, .enter = enter, .leave = leave,
    .fill_rect = fill_rect, .blit = blit,
    .bb_pitch = HE_PITCH, .bb_format = GFX_BB_PACKED8,
    .modes = modes, .mode_count = 1, .child_defaults = child_defaults,
    .native_ops = &native, .native_provider = &gfx_backend_hal_emu, .native_release = draw_release
};
