#include "kdebug_measure.h"
#include "backend_of_fb.h"
#include "kstring.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "pgalloc.h"
#include "gfx_present_contract.h"
#include "sys/hal/gfx/palette.h"

enum { OF_FB_LEASE_FIRST = 16, OF_FB_LEASE_COUNT = 240 };
static struct of_fb_desc fb;
static GfxMode modes[3];
static u32 scale, x0, y0;
static int live;
/* Full V2 flips may scan a surface independent of the v1 CLIENT. saved then
 * retains that committed image, including subsequent partial presents. */
static int external_scanout;

static u8 scan_index[256];
static int remapped;
/* Private logical INDEX8 image. Keep this full frame outside the kernel heap
 * shared with the resident font and its decompression buffer. */
static u8 *saved;
static unsigned saved_pages;
static int origin;
static void transfer(const u8 *src, u32 pitch, int x, int y, int w, int h);

static void reset_origin(void)
{
    origin = 0;
    gfx_scroll_reset_origin();
}

static void use_mode(void)
{
    const GfxMode *m = gfx_backend_mode(&gfx_backend_of_fb);
    fb.width = m->width;
    fb.height = m->height;
    u32 sx = modes[0].width / fb.width, sy = modes[0].height / fb.height;
    scale = sx < sy ? sx : sy;
    x0 = ((modes[0].width - scale * fb.width) / 2) & ~3u;
    y0 = (modes[0].height - scale * fb.height) / 2;
}

static void clear_margins(void)
{
    u32 width = scale * fb.width, height = scale * fb.height;
    if (width == modes[0].width && height == modes[0].height) return;
    u32 black = scan_index[0] * 0x01010101u;
    for (u32 y = fb.protected_rows; y < modes[0].height; y++) {
        volatile u32 *dest = (volatile u32 *)(fb.display + y * fb.pitch);
        u32 right = 0;
        if (y >= y0 && y < y0 + height) {
            for (u32 x = 0; x < x0 / 4; x++) dest[x] = black;
            right = x0 + width;
        }
        for (u32 x = right / 4; x < modes[0].width / 4; x++) dest[x] = black;
    }
}

void of_fb_select(const GfxMode *m)
{
    gfx_backend_of_fb.selected_mode = m;
    use_mode();
    clear_margins();
}

void of_fb_reset_frame(void)
{
    use_mode();
    clear_margins();
    external_scanout = 0;
    reset_origin();
    kmemset(saved, 0, fb.width * fb.height);
    transfer(0, 0, 0, 0, fb.width, fb.height);
}

void of_fb_scroll(int y)
{
    if (!live || origin == y) return;
    origin = y;
    transfer(0, 0, 0, 0, fb.width, fb.height);
}

int of_fb_ready(void) { return live; }
void of_fb_unbind(void)
{
    live = 0;
    if (saved) pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, V2P(saved) / PAGE_SIZE, saved_pages);
    saved = 0;
    fb = (struct of_fb_desc){0};
    gfx_backend_of_fb.bb_base = 0;
    gfx_backend_of_fb.bb_size = 0;
    gfx_backend_of_fb.mode_count = 0;
    gfx_backend_of_fb.selected_mode = 0;
}
static void send_boot_colors(unsigned first, unsigned count)
{
    for (unsigned i = first; i < first + count; ++i)
        fb.write_color(fb.palette_ctx, i, fb.clut[i][0], fb.clut[i][1], fb.clut[i][2]);
}

int of_fb_register_palette(of_fb_write_color_fn write, void *ctx)
{
    if (!live || !fb.clut || !write || !ctx) return OS32_ERR_INVAL;
    if (fb.write_color) return OS32_ERR_BUSY;
    fb.write_color = write;
    fb.palette_ctx = ctx;
    send_boot_colors(0, 256);
    return 0;
}

void of_fb_leave_palette(void)
{
    if (live && fb.write_color) send_boot_colors(0, 256);
}

int of_fb_bind(const struct of_fb_desc *d)
{
    of_fb_unbind();
    /* Complete words only: an odd final word cannot preserve VRAM padding
     * without reading VRAM. Reject that layout rather than touch padding. */
    if (!d || !d->display || !d->shadow || d->display == d->shadow ||
        ((u32)d->display & 3) || !d->width || d->width > 65535 ||
        (d->width & 3) || d->protected_rows > d->height || !d->height || d->height > 65535 ||
        (d->pitch & 3) || d->pitch < d->width ||
        d->shadow_pitch < d->width || d->height > d->bytes / d->pitch ||
        d->height > d->shadow_bytes / d->shadow_pitch) return OS32_ERR_INVAL;
    /* Both dimensions are bounded to 16 bits above. */
    u32 pfn;
    saved_pages = 1 + (d->width * d->height - 1) / PAGE_SIZE;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, saved_pages, MEM_POOL_BASE / PAGE_SIZE,
            pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &pfn)) return OS32_ERR_NOSPC;
    saved = P2V(pfn * PAGE_SIZE);
    fb = *d;
    for (int i = 0; i < 256; i++) scan_index[i] = i;
    remapped = 0;
    modes[0] = (GfxMode){.width = d->width, .height = d->height,
                        .format = GFX_FMT_PACKED8, .pitch = d->shadow_pitch};
    gfx_backend_of_fb.bb_base = d->shadow;
    gfx_backend_of_fb.bb_pitch = d->shadow_pitch;
    gfx_backend_of_fb.bb_size = d->shadow_bytes;
    gfx_backend_of_fb.mode_count = 1;
    if (!(d->width % 8) && !(d->height % 2) &&
        d->width / 2 >= OF_FB_HALF_MIN_W && d->height / 2 >= OF_FB_HALF_MIN_H) {
        modes[1] = (GfxMode){.width = d->width / 2, .height = d->height / 2,
                            .format = GFX_FMT_PACKED8, .pitch = d->shadow_pitch, .hw_mode = 2};
        gfx_backend_of_fb.mode_count = 2;
    }
    u32 count = gfx_backend_of_fb.mode_count;
    if (d->width >= OF_FB_HALF_MIN_W && d->height >= OF_FB_HALF_MIN_H &&
        (modes[count - 1].width != OF_FB_HALF_MIN_W ||
         modes[count - 1].height != OF_FB_HALF_MIN_H)) {
        modes[count] = (GfxMode){.width = OF_FB_HALF_MIN_W, .height = OF_FB_HALF_MIN_H,
                                .format = GFX_FMT_PACKED8, .pitch = d->shadow_pitch,
                                .hw_mode = count + 1};
        gfx_backend_of_fb.mode_count++;
    }
    if (fb.write_color) send_boot_colors(0, 256);
    of_fb_reset_frame();
    live = 1;
    return 0;
}
static int validate_source(const u8 *src, u32 pitch, u32 bytes)
{
    if (!live) return OS32_ERR_STALE;
    if (!src || src == fb.display || pitch < fb.width ||
        fb.height > bytes / pitch) return OS32_ERR_INVAL;
    return 0;
}

static void transfer_scaled(u32 row, u32 dest_row, u32 first, u32 end)
{
    const u8 *in = saved + row * fb.width + first;
    /* Stage one physical span after the committed logical image. */
    u8 *line = saved + fb.width * fb.height;
    u32 bytes = 0;
    for (u32 i = 0; i < end - first; i++) {
        u8 pixel = scan_index[in[i]];
        for (u32 j = 0; j < scale; j++) line[bytes++] = pixel;
    }
    for (u32 k = 0; k < scale; k++) {
        u32 y = y0 + scale * dest_row + k;
        if (y < fb.protected_rows) continue;
        volatile u32 *dest = (volatile u32 *)(fb.display + y * fb.pitch + x0 + scale * first);
        for (u32 i = 0; i < bytes / 4; i++) dest[i] = ((const u32 *)line)[i];
        KDEBUG_ACCOUNT(gfx_counters.present_bytes += bytes);
    }
}

static void transfer(const u8 *src, u32 pitch, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0 || x >= (int)fb.width || y >= (int)fb.height) return;
    /* Clip without signed overflow for arbitrary v1 rectangles. */
    long long right = (long long)x + w, bottom = (long long)y + h;
    if (right <= 0 || bottom <= 0) return;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > fb.width) right = fb.width;
    if (bottom > fb.height) bottom = fb.height;
    for (u32 row = y; row < (u32)bottom; row++) {
        u32 first = (u32)x & ~3u, end = ((u32)right + 3) & ~3u;
        u8 *indices = saved + row * fb.width + first;
        if (src) kmemcpy(saved + row * fb.width + x, src + row * pitch + x, right - x);
        int dest_row = (int)row - origin;
        if (dest_row < 0) dest_row += fb.height;
        if (fb.width * fb.height < (u32)modes[0].width * modes[0].height) {
            transfer_scaled(row, dest_row, first, end);
            continue;
        }
        if ((u32)dest_row < fb.protected_rows) continue;
        const u8 *source = indices;
        volatile u32 *dest = (volatile u32 *)(fb.display + dest_row * fb.pitch + first);
        u32 words = (end - first) / sizeof(u32);
        /* Include committed neighbors from saved in the two edge words.
         * Native loads and stores preserve the byte order on both endian CPUs.
         * bind ensures display and its pitch are word aligned; source rows need not be. */
        if (remapped) {
            for (u32 i = 0; i < words; i++) {
                u32 word = 0;
                for (unsigned j = 0; j < sizeof(word); j++) {
                    unsigned shift = __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__ ? 3 - j : j;
                    word |= (u32)scan_index[*source++] << (8 * shift);
                }
                dest[i] = word;
            }
        } else if (!((u32)source & 3)) {
            const u32 *aligned = (const u32 *)source;
            for (u32 i = 0; i < words; i++) dest[i] = aligned[i];
        } else {
            for (u32 i = 0; i < words; i++) {
                u32 word;
                kmemcpy(&word, source + i * sizeof(word), sizeof(word));
                dest[i] = word;
            }
        }
        KDEBUG_ACCOUNT(gfx_counters.present_bytes += (end - first));
    }
    __sync_synchronize();
}

int of_fb_copy(const u8 *src, u32 pitch, u32 bytes, int x, int y, int w, int h)
{
    int rc = validate_source(src, pitch, bytes);
    if (rc) return rc;
    transfer(src, pitch, x, y, w, h);
    return 0;
}

int of_fb_replace(const u8 *src, u32 pitch, u32 bytes)
{
    int rc = validate_source(src, pitch, bytes);
    if (rc) return rc;
    reset_origin();
    external_scanout = src != fb.shadow;
    transfer(src, pitch, 0, 0, fb.width, fb.height);
    return 0;
}
static int query(GFX_ScreenInfo *out)
{
    if (!out) return OS32_ERR_INVAL;
    if (!live) {
        *out = (GFX_ScreenInfo){0};
        return OS32_ERR_STALE;
    }
    const GfxMode *m = gfx_backend_mode(&gfx_backend_of_fb);
    *out = (GFX_ScreenInfo){.width = m->width, .height = m->height,
                            .lease_first = fb.clut ? OF_FB_LEASE_FIRST : 0,
                            .lease_count = fb.clut ? OF_FB_LEASE_COUNT : 0,
                            .bpp = 8, .format = GFX_FMT_PACKED8};
    return 0;
}
int of_fb_row(void *ctx, int x, int y, u32 n, const void *in)
{
    (void)ctx;
    kmemcpy(saved + y * fb.width + x, in, n);
    transfer(0, 0, x, y, n, 1);
    return 0;
}

int of_fb_present(int x, int y, int w, int h)
{
    if (!live) return OS32_ERR_STALE;
    if (w <= 0 || h <= 0) return OS32_ERR_INVAL;
    int rc = of_fb_copy(fb.shadow, fb.shadow_pitch, fb.shadow_bytes, x, y, w, h);
    KDEBUG_ACCOUNT(if (!rc) gfx_counters.commits++);
    return rc;
}
static int set_mode(u32 id) { return !live ? OS32_ERR_STALE : id == 1 ? 0 : OS32_ERR_NOSYS; }
static void noop(void) { }
static int nearest_clut(int red, int green, int blue)
{
    int best = 0, distance = 3 * 255 * 255 + 1;
    for (int j = 0; j < 256; ++j) {
        int r = red - fb.clut[j][0], g = green - fb.clut[j][1], b = blue - fb.clut[j][2];
        int d = r*r + g*g + b*b;
        if (d < distance) { best = j; distance = d; }
    }
    return best;
}

static void legacy_color(unsigned index, u32 rgb)
{
    palette_shadow_set(index, (((rgb >> 16) & 255) + 8) / 17,
                       (((rgb >> 8) & 255) + 8) / 17, ((rgb & 255) + 8) / 17);
}

void of_fb_enter_frame(void)
{
    if (fb.clut) {
        for (unsigned i = 0; i < 256; ++i) {
            const u8 *c = fb.clut[i];
            u32 rgb;
            if (fb.write_color) {
                rgb = gfx_palette_default256(i);
                fb.write_color(fb.palette_ctx, i, rgb >> 16, rgb >> 8, rgb);
            } else {
                rgb = (u32)c[0] << 16 | (u32)c[1] << 8 | c[2];
            }
            gfx2_pal_set(i, 1, &rgb);
            if (i < 16) legacy_color(i, rgb);
            scan_index[i] = i;
        }
        remapped = 0;
    }
    of_fb_reset_frame();
}

static int map_color(int index, int r, int g, int b)
{
    if (fb.write_color) {
        fb.write_color(fb.palette_ctx, index, r, g, b);
        return 0;
    }
    int best = nearest_clut(r, g, b);
    if (scan_index[index] == best) return 0;
    remapped += (best != index) - (scan_index[index] != index);
    scan_index[index] = best;
    return 1;
}

static void repaint_palette(int changed)
{
    if (changed) {
        transfer(0, 0, 0, 0, fb.width, fb.height);
        clear_margins();
        KDEBUG_ACCOUNT(gfx_counters.commits++);
    }
}

int of_fb_apply_palette(void *ctx, u32 first, u32 count, const u32 *colors)
{
    (void)ctx;
    if (!live) return OS32_ERR_STALE;
    if (!fb.clut) return OS32_ERR_NOSYS;
    if (!colors || first >= 256 || !count || count > 256 - first) return OS32_ERR_INVAL;
    int changed = 0;
    for (u32 i = 0; i < count; ++i) {
        u32 c = colors[i];
        changed |= map_color(first + i, (c >> 16) & 255, (c >> 8) & 255, c & 255);
    }
    repaint_palette(changed);
    for (u32 i = 0; i < count && first + i < 16; ++i) legacy_color(first + i, colors[i]);
    return 0;
}

static int replace_palette(int first, int count, const u8 *rgb, int restoring)
{
    if (!live) return OS32_ERR_STALE;
    if (!fb.clut) return OS32_ERR_NOSYS;
    if (!rgb || first < 0 || first >= 256 ||
        count <= 0 || count > 256 - first) return OS32_ERR_INVAL;
    if (!restoring && (!fb.palette_allowed || !fb.palette_allowed())) return OS32_ERR_BUSY;
    int changed = 0;
    for (int i = first; i < first + count; i++, rgb += 3) {
        changed |= map_color(i, (rgb[0] & 15) * 17, (rgb[1] & 15) * 17, (rgb[2] & 15) * 17);
        palette_shadow_set(i, rgb[0], rgb[1], rgb[2]);
    }
    repaint_palette(changed);
    return 0;
}

int of_fb_palette(int first, int count, const u8 *rgb)
{
    /* Changing the mapping repaints the committed image. */
    return replace_palette(first, count, rgb, 0);
}

int of_fb_restore_palette(int first, int count, const u8 *rgb)
{
    return replace_palette(first, count, rgb, 1);
}
static void palette(int first, int count, const u8 *rgb)
{
    (void)of_fb_palette(first, count, rgb);
}

static int of_fb_child_defaults(void)
{
    kmemset(fb.shadow, 0, fb.shadow_pitch * fb.height);
    of_fb_enter_frame();
    return 0;
}

GfxBackend gfx_backend_of_fb = {
    .native_provider = &gfx_backend_of_fb, .native_ops = &of_fb_draw_ops,
    .native_release = of_fb_draw_release,
    .child_defaults = of_fb_child_defaults,
    .name = "of_fb", .probe = of_fb_ready, .prepare = noop, .init = noop,
    .query = query, .shutdown = of_fb_unbind, .enter = noop, .leave = noop,
    .present_rect = of_fb_present, .set_palette = palette, .set_mode = set_mode,
    .bb_format = GFX_BB_PACKED8, .modes = modes, .v2 = &of_fb_v2,
};
