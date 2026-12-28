/* NP21/W hal-emu の起動、v1 と描画面。 */
#include "reboot.h"
#include "sys/kern/mm/kmalloc.h"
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

/* 1 つの大きさにつき 256 色・16 bit・32 bit の 3 つ。GeForce の画面の表と同じ大きさ。 */
#define HE_ROW(w, bytes) (((w) * (bytes) + HE_ALIGN - 1) & ~(HE_ALIGN - 1))
#define HE_MODE3(id, w, h) \
    {w, h, GFX_FMT_PACKED8, 8, id, 0, HE_ROW(w, 1)}, \
    {w, h, GFX_FMT_RGB565, 16, id + 1, 0, HE_ROW(w, 2)}, \
    {w, h, GFX_FMT_XRGB8888, 32, id + 2, 0, HE_ROW(w, 4)}

static const GfxMode modes[] = {
    HE_MODE3(1, 640, 480),
    HE_MODE3(4, 800, 600),
    HE_MODE3(7, 1024, 768),
    HE_MODE3(10, 640, 400),
    HE_MODE3(13, 720, 400),
    HE_MODE3(16, 848, 480),
    HE_MODE3(19, 1152, 864),
    HE_MODE3(22, 1280, 720),
    HE_MODE3(25, 1280, 768),
    HE_MODE3(28, 1280, 800),
    HE_MODE3(31, 1280, 960),
    HE_MODE3(34, 1280, 1024),
    HE_MODE3(37, 1360, 768),
    HE_MODE3(40, 1366, 768),
    HE_MODE3(43, 1400, 1050),
    HE_MODE3(46, 1440, 900),
    HE_MODE3(49, 1600, 900),
    HE_MODE3(52, 1600, 1200),
    HE_MODE3(55, 1680, 1050),
    HE_MODE3(58, 1920, 1080),
    HE_MODE3(61, 1920, 1200),
};

static u32 client, display;   /* 面の物理番地 */
static bool shown, failed;
static u32 colors[HE_COLORS];

u32 he_vram, he_heap_bytes;

u32 he_send_raw(struct he_cmd c)
{
    static struct he_cmd cmd __attribute__((aligned(64)));
    c.magic = HE_ID;
    cmd = c;
    /* 装置は主記憶を直に読み書きする。 */
    __asm__ volatile("" : : : "memory");
    outpd(HE_PORT, V2P(&cmd));
    __asm__ volatile("" : : : "memory");
    KDEBUG_ACCOUNT(gfx_counters.hw_ops++);
    KDEBUG_ACCOUNT(gfx_counters.io_accesses += 2);
    return inpd(HE_STATUS);
}

int he_send(struct he_cmd c)
{
    switch (he_send_raw(c)) {
    case HE_OK: return 0;
    case HE_UNSUPPORTED: return OS32_ERR_NOSYS;
    case HE_BUSY: return OS32_ERR_BUSY;
    default: return OS32_ERR_IO;
    }
}

static u32 at(u32 base, int x, int y) { return base + y * HE_PITCH + x; }

static int fill(u32 dst, int w, int h, u32 color)
{
    return he_send((struct he_cmd){.fmt = HE_INDEX8, .op = HE_FILL, .dst = dst, .dp = HE_PITCH,
                                  .w = w, .h = h, .fg = color});
}

static int copy(u32 dst, u32 src, int w, int h)
{
    return he_send((struct he_cmd){.fmt = HE_INDEX8, .op = HE_COPY, .dst = dst, .dp = HE_PITCH,
                                  .w = w, .h = h, .src = src, .sp = HE_PITCH});
}

static int load_palette(u32 first, u32 count)
{
    return he_send((struct he_cmd){.fmt = HE_INDEX8, .op = HE_SET_PALETTE, .src = V2P(colors + first),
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

static int reset_device(void *ctx)
{
    outpd(HE_PORT, 0);
    return 0;
}

int __attribute__((cold)) hal_emu_boot_reserve(void)
{
    client = reserve(LEDGER_OWNER_BOOT, LEDGER_ROLE_CLIENT);
    display = client ? reserve(LEDGER_OWNER_KERNEL, LEDGER_ROLE_DISPLAY) : 0;
    if (!client) return 0;
    if (display) {
        u32 pages = pgalloc_limit_pfn() / 4, first;
        if (pages > HE_VRAM_MAX / PAGE_SIZE) pages = HE_VRAM_MAX / PAGE_SIZE;
        if (pages > HE_WORK / PAGE_SIZE &&
            pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, pages, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                                  pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &first)) {
            static struct reboot_hook hook = {.run = reset_device};
            he_vram = first * PAGE_SIZE;
            he_heap_bytes = pages * PAGE_SIZE - HE_WORK;
            sys_register_reboot(&hook);
            return 1;
        }
        ledger_surface_release(ledger_surface_find(LEDGER_SF_HAL_EMU, LEDGER_ROLE_DISPLAY) -
                               ledger_surfaces);
        display = 0;
    }
    ledger_surface_release(ledger_surface_find(LEDGER_SF_HAL_EMU, LEDGER_ROLE_CLIENT) -
                           ledger_surfaces);
    return 0;
}

/* ---- 共通の入口 ---- */
static int probe(void) { return display && !failed; }

static void enter(void)
{
    shown = !he_set_front(display, HE_PITCH, HE_WIDTH, HE_HEIGHT, HE_INDEX8);
}

/* 装置を外すと、エミュレータが PC-98 の画面を出し直す。 */
static void leave(void)
{
    if (shown) (void)he_send((struct he_cmd){.fmt = HE_INDEX8, .op = HE_DISABLE});
    shown = false;
}

static int child_defaults(void)
{
    for (u32 i = 0; i < HE_COLORS; ++i) colors[i] = gfx_palette_default256(i);
    int rc = fill(client, HE_WIDTH, HE_HEIGHT, 0);
    if (!rc) rc = fill(display, HE_WIDTH, HE_HEIGHT, 0);
    if (!rc) rc = load_palette(0, HE_COLORS);
    if (!rc) {
        u16 *rgb = P2V(he_work_pa());
        for (u32 c = 0; c < 3; ++c)
            for (u32 i = 0; i < HE_COLORS; ++i)
                rgb[c * HE_COLORS + i] = i * 257;
        rc = he_send((struct he_cmd){.op = HE_GAMMA, .src = he_work_pa(), .fmt = HE_INDEX8});
    }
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

/* ---- HAL v2 の描画面 ---- */
struct he_draw {
    struct gfx2_surf *surf, ram;
};

static int native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    return OS32_ERR_INVAL;
}

static int bind_screen(void *provider, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    struct he_draw *d = kmalloc(sizeof(*d));
    if (!d) return OS32_ERR_NOSPC;
    struct gfx2_surf *s = out->backing;
    if (!s) {
        u32 pitch = (m->w * gfx2_fmt_bytes(m->fmt) + HE_ALIGN - 1) & ~(HE_ALIGN - 1);
        s = &d->ram;
        *s = (struct gfx2_surf){.owner = LEDGER_OWNER_KERNEL, .pool = GFX2_POOL_SYSMEM,
              .w = m->w, .h = m->h, .fmt = m->fmt, .pitch = pitch, .bytes = pitch * m->h};
        int rc = gfx2_sysmem_alloc(s, s->owner);
        if (rc) {
            kfree(d);
            return rc;
        }
    }
    d->surf = s;
    out->ctx = d;
    out->display_fmt = out->transfer_fmt = m->fmt;
    out->draw = (struct gfx2_alias_desc){.w = s->w, .h = s->h, .fmt = s->fmt, .pool = s->pool,
        .pitch = s->pitch, .bytes = s->bytes, .gpu_off = s->gpu_off, .kva = s->kva};
    return 0;
}

static void draw_release(void *ctx)
{
    struct he_draw *d = ctx;
    if (d->surf == &d->ram) gfx2_sysmem_free(&d->ram);
    kfree(d);
}

static int check_native(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    *how = GFX2_HOW_NOSUPPORT;
    return 0;
}

static int run_native(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed)
{
    return OS32_ERR_NOSYS;
}

static int rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    struct gfx2_surf *s = ((struct he_draw *)ctx)->surf;
    u32 cpp = gfx2_fmt_bytes(s->fmt);
    u8 *line = P2V(he_surf_pa(s) + r->y * s->pitch + r->x * cpp);
    for (int j = 0; j < r->h; ++j, line += s->pitch, p += pitch) {
        if (write) kmemcpy(line, p, r->w * cpp);
        else kmemcpy(p, line, r->w * cpp);
    }
    return 0;
}

static int present(void *ctx, const struct gfx2_rect *r)
{
    return he_present(((struct he_draw *)ctx)->surf, r);
}

static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    return he_front_row(x, y, n, in);
}

int he_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    kmemcpy(colors + first, rgb, count * sizeof(*rgb));
    return load_palette(first, count);
}

static const struct native_ops native = {
    .native_mode = native_mode, .bind_screen = bind_screen, .check_native = check_native,
    .run_native = run_native, .rows = rows, .present = present,
    .front_row = front_row, .palette = he_palette
};

GfxBackend gfx_backend_hal_emu = {
    .name = "hal-emu", .probe = probe, .init = init, .query = query, .shutdown = leave,
    .present_rect = present_rect, .set_palette = set_palette, .enter = enter, .leave = leave,
    .fill_rect = fill_rect, .blit = blit,
    .bb_pitch = HE_PITCH, .bb_format = GFX_BB_PACKED8,
    .modes = modes, .mode_count = sizeof(modes) / sizeof(modes[0]),
    .v2 = &hal_emu_v2, .child_defaults = child_defaults,
    .layers = &he_layers,
    .native_ops = &native, .native_provider = &gfx_backend_hal_emu, .native_release = draw_release
};
