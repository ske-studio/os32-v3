#include "kprintf.h"
#include "gfx2_int.h"
#include "layer_private.h"
#include "extended.h"
#include "os32_gfx2_video.h"
#include "os32_gfx2_ext2d.h"
#include "os32_kapi_slots.h"
#include "os32_kapi_shared.h"
#include "appslot.h"
#include "exec_font_guard.h"
#include "exec_font_lease.h"
#include "fd_redirect.h"
#include "gui.h"
#include "paging.h"
#include "pgalloc.h"
#include "ring3_str.h"
#include "shell_service.h"
#include "display_provider.h"
#include "palette.h"
#ifdef __PPC__
#include "exec_arch.h"
#include "kapi_call.h"
#include "ppc_frame.h"
#endif

_Static_assert(__builtin_offsetof(KernelAPI, gfx2_submit) == 4 * (KAPI_FN_TABLE_FIRST + KAPI_SLOT_GFX2_SUBMIT), "submit slot");
_Static_assert(__builtin_types_compatible_p(__typeof__(((KernelAPI *)0)->gfx2_submit),
               int (*)(u32, const GFX2_Op *, u32, u32, u32 *, u32 *)), "submit type");

/* Model the display provider at this ABI boundary. Exercise wrapper outputs. */
int gfx_enter_for(int id, u32 mode, u32 *a, u32 *gen)
{
    if (mode || id != APP_ID_SHELL) return OS32_ERR_INVAL;
    *a = 3;
    *gen = 17;
    return 0;
}
int gfx_leave_for(int id, u32 a) { return id == APP_ID_SHELL && a == 3 ? 0 : OS32_ERR_INVAL; }
int gfx2_display_enter(u32 mode, u32 *a, u32 *gen)
{ return gfx_enter_for(APP_ID_SHELL, mode, a, gen); }
int gfx2_display_leave(u32 a) { return gfx_leave_for(APP_ID_SHELL, a); }

static u32 gone_words[3] = {0x12345678, ~0u, 0x87654321};
static u32 words[2] = {0xcafebabe, 0x1234abcd};
static GFX2_ExtCaps slot_caps;
static union { GFX2_ExtHeader h; GFX2_MaskedRop m; GFX2_Composite c; GFX2_VideoUpload upload; GFX2_VideoBlit blit; } payload;
static u32 available;
static u8 pixel, source_rows[5][8], tile[40];
static u8 caller_pages[2][8192] __attribute__((aligned(4096)));
static u8 (*output_rows)[13];
static u32 output_limit, rb_begins, tile_allocs, native_calls;
static u8 draw_dirty;
static int native_rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *data, u32 pitch)
{
    (void)ctx;
    if (data != tile || r->h != 1 || pitch != (u32)r->w) return OS32_ERR_INVAL;
    if (r->w == 1 && !r->x && !r->y) {
        if (write) pixel = *data;
        else *data = pixel;
    } else {
        if (write || r->x != 3 || r->y != (i32)native_calls + 2 || r->w != 5)
            return OS32_ERR_INVAL;
        __builtin_memcpy(data, &source_rows[r->y][3], 5);
    }
    ++native_calls;
    return 0;
}
static const struct native_ops rows_ops = {.rows=native_rows};
static void bind_draw(void)
{
    gfx2_surfs[1].role = GFX2_ROLE_DRAW;
    gfx2_surfs[1].fmt = GFX2_FMT_INDEX8;
    gfx2_adapters[3].head[0].binding = (struct gfx2_binding){
        .ops=&rows_ops, .alias=&gfx2_surfs[1], .generation=17, .dirty=&draw_dirty,
        .screen={.display_fmt=GFX2_FMT_INDEX8,.transfer_fmt=GFX2_FMT_INDEX8,.draw.w=8}};
}
static u32 rb_done, rb_fence, rb_how;
static GFX2_Op rb_op;
static void video_payload(u32 code)
{
    GFX2_VideoFrame f = {.fmt=1,.w=2,.h=1};
    if (code == 3) {
        payload.upload = (GFX2_VideoUpload){.f=f};
        available = sizeof(payload.upload);
    } else {
        payload.blit = (GFX2_VideoBlit){.f=f, .src={0,0,2,1}, .target={0,0,2,1}, .op=2};
        available = sizeof(payload.blit);
    }
}

#define target gfx2_surfs[1]
int gfx2_cpu_visible(const struct gfx2_surf *s) { return !!s->kva; }
int gfx2_cpu_begin(struct gfx2_surf *, u32, u32) { ++rb_begins; return 0; }
void gfx2_cpu_end(struct gfx2_surf *, u32, const struct gfx2_rect *) {}

static GFX2_Op shape;
static struct {
    u32 before;
    GFX2_SessionInfo value;
    u32 after;
} session = {0x1234abcd, {1, 2, 3, 4, 5, 6, 7, 8}, 0xcafebabe};
static const char path[] = "/data/example.osri";
static const char *osri_path;
static u32 osri_duration;
static unsigned osri_calls;
static const GfxMode planar = {.width = 640, .height = 400, .format = GFX_FMT_PLANAR4};
static PaletteEntry dac[16];
static void record_rgb444(int first, int count, const u8 *rgb)
{
    for (int i = 0; i < count && first + i < 16; ++i) {
        dac[first + i] = (PaletteEntry){rgb[3*i], rgb[3*i+1], rgb[3*i+2]};
        palette_shadow_set(first + i, rgb[3*i], rgb[3*i+1], rgb[3*i+2]);
    }
}

static GfxBackend device = {.modes = &planar, .mode_count = 1,
                            .set_palette = record_rgb444};
static u32 palette_calls, palette_first, palette_count, palette_color;
static int record_palette(void *ctx, u32 first, u32 count, const u32 *rgb)
{
    (void)ctx;
    ++palette_calls;
    palette_first = first;
    palette_count = count;
    palette_color = rgb[0];
    return 0;
}
static int apply_palette(void *ctx, u32 first, u32 count, const u32 *rgb)
{
    if (ctx != &device) return OS32_ERR_INVAL;
    for (u32 i = 0; i < count && first + i < 16; ++i) {
        u32 color = rgb[i];
        dac[first + i] = (PaletteEntry){(color >> 16 & 255) / 17,
            (color >> 8 & 255) / 17, (color & 255) / 17};
    }
    return record_palette(ctx, first, count, rgb);
}

static const struct gfx_provider legacy_provider = {.v1 = &device};
static const struct gfx_provider wired_provider = {.v1 = &device, .apply_palette = apply_palette};
static AppSlot shell = {.state = APP_STATE_RUNNING};
static int current = APP_ID_SHELL;
static int owner = GUI_SHELL_OWNER;
static unsigned lookups, reads, writes;
static const WmGfx *wm;
static const void *wm_header, *wm_out;
volatile int ring3_in_syscall, ring3_wm_depth;

int appslot_cur(void) { return current; }

int appslot_gfx_arm(u32 enable) { (void)enable; return OS32_ERR_BUSY; }
i32 gfx_screen_owner(void) { return APP_ID_SHELL; }
void *kmemset(void *dst, int value, u32 n) { return __builtin_memset(dst, value, n); }
void *kmemcpy(void *dst, const void *src, u32 n) { return __builtin_memcpy(dst, src, n); }
int memcmp(const void *a, const void *b, u32 n)
{
    const u8 *x = a, *y = b;
    for (u32 i = 0; i < n; ++i)
        if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}
int display_provider_shadow_push(int, int, int, int) { __builtin_trap(); }
int appslot_gui_present_ok(void) { return 1; }
void gfx_policy_scan_changed(void) {}
int display_provider_present_ok(void) { return 1; }
int gfxsync_mode(const GfxSyncCtx *) { __builtin_trap(); }
void *kmalloc(u32 n) {
    if ((n != 5 && n != 1) || tile_allocs) __builtin_trap();
    ++tile_allocs;
    return tile;
}
void kfree(void *p) {
    if (p != tile || tile_allocs != 1) __builtin_trap();
    --tile_allocs;
}
int gfxsync_read_rows(GfxSyncCtx *, u32, u32, u32, u32, u8 *, u32)
{ __builtin_trap(); }
int gfxsync_write_rows(GfxSyncCtx *, u32, u32, u32, u32, const u8 *, u32)
{ __builtin_trap(); }
int ring3_user_range_writable(u32 p, u32 n) {
    if (p == (u32)output_rows) return n <= output_limit;
    return n == 4 && (p == (u32)&rb_done || p == (u32)&rb_fence || p == (u32)&rb_how);
}
AppSlot *appslot_get(int id) { return id == APP_ID_SHELL ? &shell : 0; }
int res_owner_get(void) { return owner; }
int ring3_call_from_user(void) { return ring3_guard_active(ring3_in_syscall, ring3_wm_depth); }
u32 paging_kernel_pd_phys(void) { return 0x123000; }
void *kzalloc(u32) { __builtin_trap(); }
u32 pgalloc_limit_pfn(void) { __builtin_trap(); }
int pgalloc_alloc_n_owner(u32, int, u32, u32, u32, u32 *) { __builtin_trap(); }
int pgalloc_free_n_owner(u32, u32, int) { __builtin_trap(); }

/* Publishing the real table also retains unrelated font entries. */
#if OS32_HOOK_FONT_LEASE
#define FONT_ENTRY(name) font_lease_##name
#else
#define FONT_ENTRY(name) exec_font_lease_##name
#endif
i32 FONT_ENTRY(shell_open)(const char *, u32, u32 *, u32 *) { __builtin_trap(); }
i32 FONT_ENTRY(shell_read_at)(u32, u32, u32, void *, u32) { __builtin_trap(); }
i32 FONT_ENTRY(shell_validate)(u32, u32) { __builtin_trap(); }
i32 FONT_ENTRY(shell_close)(u32, u32) { __builtin_trap(); }
void FONT_ENTRY(close_shell)(void) {}
void boot_settled(void) { __builtin_trap(); }
int boot_rescue(void) { __builtin_trap(); }
#if OS32_HOOK_FONT_GUARD
int font_guard_run(int (*)(void *), void *) { __builtin_trap(); }
#else
int exec_font_guard_run(int (*)(void *), void *) { __builtin_trap(); }
#endif

static int trusted_shell(const struct caller_access *c)
{
    return c->origin == CALLER_TRUSTED && c->app_id == APP_ID_SHELL &&
           c->as == 0 && c->pd_phys == paging_kernel_pd_phys() &&
           c->owner == LEDGER_OWNER_GSHELL && c->generation == 0;
}

int ring3_user_range_ok(u32 p, u32 n)
{
    return (p == (u32)&rb_op && n == sizeof(rb_op)) || (p == (u32)&payload.h && n == sizeof(payload.h)) ||
           (p == (u32)&shape && n == sizeof(shape));
}
int ring3_user_ranges_writable(u32 va, u32 la, u32 vb, u32 lb)
{
    if (va == (u32)&gone_words[1]) return la == 4 && !vb && !lb;
    if (va == (u32)&slot_caps) return la == sizeof(slot_caps) && !vb && !lb;
    if (va == (u32)&session.value) return la == sizeof(session.value) && !vb && !lb;
    if (va == (u32)words && la == sizeof(words)) return !vb && !lb;
    return va == (u32)words && la == 4 &&
           ((!vb && !lb) || (vb == (u32)(words + 1) && lb == 4));
}
void ring3_fault_kill(void) { __builtin_trap(); }
struct gfx2_adapter *__real_gfx2_adapter_get(u32 a);
struct gfx2_adapter *__wrap_gfx2_adapter_get(u32 a)
{
    lookups++;
    return __real_gfx2_adapter_get(a);
}
int caller_access_get_user(struct caller_access *out) { *out = (struct caller_access){.origin = CALLER_USER, .app_id = APP_ID_SHELL}; return 1; }
int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)
{ (void)c; (void)src; (void)len; __builtin_trap(); }
int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 len)
{
    reads++;
    if (len != sizeof(payload.h) && (src != &payload || len > available)) return 0;
    if (c->origin == CALLER_USER ? src != &payload.h : !trusted_shell(c) || src != wm_header)
        return 0;
    __builtin_memcpy(dst, src, len);
    return 1;
}
int copy_to_caller(const struct caller_access *c, void *dst, const void *src, u32 len)
{
    if (dst == &wm && len == sizeof(wm) && trusted_shell(c)) {
        wm = *(const WmGfx *const *)src;
        return 1;
    }
    writes++;
    if (len != sizeof(slot_caps)) return 0;
    if (c->origin == CALLER_USER ? dst != &slot_caps : !trusted_shell(c) || dst != wm_out)
        return 0;
    *(GFX2_ExtCaps *)dst = *(const GFX2_ExtCaps *)src;
    return 1;
}

/* Two real return-address ranges, both using stack-local input and output. */
#define SHELL_TEXT __attribute__((noipa, section("wm_shell_text")))
extern const char __start_wm_shell_text[], __stop_wm_shell_text[];

static SHELL_TEXT int get_wm_table(void)
{
    volatile int rc = g_shell_service.gfx_table_get(1, sizeof(*wm), &wm);
    return rc;
}

#define WM_CALLER(attr, name) \
    static attr int name(int valid) \
    { \
        GFX2_ExtHeader header = {GFX2_EXT_MPEG_BLOCK, 340}; \
        GFX2_ExtCaps out = {11, 22, 33, 44}; \
        u32 reserved[2] = {0x12345678, 0xabcdef01}; \
        wm_header = &header; \
        wm_out = &out; \
        lookups = reads = writes = 0; \
        int ext_rc = wm->extended(3, 17, &header); \
        int caps_rc = wm->ext_caps(3, 17, GFX2_EXT_MPEG_BLOCK, &out); \
        unsigned ext_lookups = lookups; \
        int gen_rc = wm->adapter_gen(3, reserved); \
        int absent_rc = wm->adapter_gen(0, reserved + 1); \
        wm_header = wm_out = 0; \
        if (gen_rc || absent_rc != OS32_ERR_INVAL || reserved[0] != 17 || reserved[1] != 0xabcdef01 || \
            header.code != GFX2_EXT_MPEG_BLOCK || header.bytes != 340) return 1; \
        if (valid) \
            return ext_rc != OS32_ERR_INVAL || caps_rc || \
                   ext_lookups != 2 || reads != 1 || writes != 1 || \
                   out.hw || out.now_hw || out.now_sw != 1 || out.exact != 1; \
        return ext_rc != OS32_ERR_INVAL || caps_rc != OS32_ERR_INVAL || \
               ext_lookups || reads || writes || \
               out.hw != 11 || out.now_hw != 22 || out.now_sw != 33 || out.exact != 44; \
    }

WM_CALLER(SHELL_TEXT, call_from_shell)
WM_CALLER(__attribute__((noipa)), call_outside_shell)
#undef WM_CALLER

#ifndef __PPC__
/* Keep the GF readback hook in the caller probe. The separate packet probe
 * exercises the DMA engine below this boundary. */
#include "sys/dev/video/geforce/gf_v2_ops.c"
#include "../gfx2/gf_v2_no3d.c"
int gf_v2_deadline(struct gf2_chan *c, u32 us, u32 *dl) { *dl = us; return 0; }
int gf_v2_rc(int rc) { return rc; }
int gf_vram_next(struct gf2_chan *c, u32 *cursor, struct gf_vram_reservation *out)
{ __builtin_trap(); }
static u32 downloads;
int gf3_download(struct gf3_ctx *c, const struct gf3_surface *s, struct gf3_rect r,
                 struct gf3_ram *ram, u32 dl)
{
    if (r.x != 3 || r.y != 2 + (int)downloads || r.w != 5 || r.h != 1 ||
        ram->ptr != tile || ram->bytes != 5 || ram->pitch != 5) return OS32_ERR_INVAL;
    ++downloads;
    __builtin_memcpy(ram->ptr, &source_rows[r.y][r.x], 5);
    return 0;
}
static int offer_read(void *ctx, const struct gfx2_exec *e)
{ return e->op->op == GFX2_OP_READBACK && e->op->sh == 1 ? 0 : OS32_ERR_NOSYS; }
static int finish_read(void *ctx) { return 0; }
#endif

static SHELL_TEXT int readback_one(int resident, int short_output, int edge)
{
    struct gfx2_surf saved = target;
    int draw = edge == 1, gf = edge == 2;
    if (draw) bind_draw();
    target.fmt = GFX2_FMT_INDEX8;
#ifndef __PPC__
    struct gfx2_adapter *a = &gfx2_adapters[3];
    GfxBackendV2 hooks = *a->be;
    if (gf) {
        downloads = 0;
        target.flags = 0;
        target.pool = GFX2_POOL_VRAM;
        hooks.check = offer_read;
        hooks.readback = readback;
        hooks.kick = finish_read;
        a->be = &hooks;
        a->ctx = &gf_v2_inst;
    }
#endif
    native_calls = 0;
    target.kva = &source_rows[0][0]; target.w = target.pitch = 8; target.h = 5;
    for (u32 y = 0; y < 5; ++y)
        for (u32 x = 0; x < 8; ++x) source_rows[y][x] = 8*y+x;
    output_rows = (void *)(caller_pages[resident] + 4096 - 26);
    u8 *other = caller_pages[!resident] + 4096 - 26;
    __builtin_memset(other, 0x34, 39);
    __builtin_memset(output_rows, 0x67, 3 * sizeof(*output_rows));
    tile[5] = 0xb4;
    output_limit = short_output ? 26 : 31;
    rb_op = (GFX2_Op){.op=GFX2_OP_READBACK,.src=1,.sx=3,.sy=2,.sw=5,.sh=3,
                       .pitch=13,.data=(u32)output_rows};
    rb_begins = 0; rb_how = 99;
    int query = resident ? wm->check_actual(3,17,&rb_op,&rb_how) :
                           gfx2_check_actual(3,17,&rb_op,&rb_how);
    int rc = resident ? wm->submit(3,&rb_op,1,17,&rb_done,&rb_fence) :
                        gfx2_submit(3,&rb_op,1,17,&rb_done,&rb_fence);
#ifndef __PPC__
    if (gf) {
        a->be = &gfx2_v1_shim;
        a->ctx = a;
        if (downloads != (rc ? 0u : 3u)) return 82;
    }
#endif
    if (draw) gfx2_adapters[3].head[0].binding = (struct gfx2_binding){0};
    target = saved;
    int refused = !resident && short_output;
    if (query != (refused ? OS32_ERR_INVAL : 0) || rc != query ||
        rb_how != (refused ? 99 : gf ? GFX2_HOW_HW : GFX2_HOW_SW) || rb_done != !refused ||
        rb_begins != (refused || draw ? 0u : gf ? 3u : 1u) || native_calls != ((!refused && draw) ? 3u : 0u) ||
        tile_allocs || tile[5] != 0xb4) return 82;
    for (u32 y = 0; y < 3; ++y)
        for (u32 x = 0; x < 13; ++x)
            if (other[13*y+x] != 0x34 || output_rows[y][x] != (!refused && x < 5 ? 8*(y+2)+3+x : 0x67)) return 82;
    return 0;
}

static SHELL_TEXT int readback_probe(int resident, int short_output)
{
#ifndef __PPC__
    if (readback_one(resident, short_output, 2)) return 82;
#endif
    return readback_one(resident, short_output, 0) || readback_one(resident, short_output, 1);
}

static const u32 mpeg_caps[] = {
    0x10510, 0x10520, 0x10530, 0x10540, 0x10550,
    0x20510, 0x20520, 0x20530, 0x20550,
    0x30510, 0x30520, 0x30530, 0x30540, 0x30550,
    0x40510, 0x40520, 0x40530, 0x40540, 0x40550,
};

static int caps_unchanged(const GFX2_ExtCaps *out)
{
    return out->hw == 11 && out->now_hw == 22 && out->now_sw == 33 && out->exact == 44;
}

static SHELL_TEXT int wm_video_lengths(void)
{
    GFX2_ExtHeader header;
    wm_header = &header;
    for (u32 code = 3; code <= 7; code += 4) {
        header = (GFX2_ExtHeader){code, 8};
        if (wm->extended(3, 17, &header) != OS32_ERR_INVAL) return 4;
        GFX2_MaskedRop saved = payload.m;
        video_payload(code);
        payload.h = (GFX2_ExtHeader){code, available};
        wm_header = &payload;
        if (wm->extended(3, 17, &payload.h) != OS32_ERR_STALE) return 4;
        payload.m = saved;
        wm_header = &header;
    }
    const u32 lengths[] = {0, 7, 8, 9, 339, 340, 341, U32_MAX};
    for (u32 i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
        header = (GFX2_ExtHeader){6, lengths[i]};
        int want = OS32_ERR_INVAL;
        reads = 0;
        if (wm->extended(3, 17, &header) != want || reads != 1) return 4;
    }
    wm_header = NULL;
    GFX2_ExtCaps out = {11, 22, 33, 44};
    wm_out = &out;
    if (wm->ext_caps(3, 17, 6, &out) || out.hw || out.now_hw || out.now_sw != 1 || out.exact != 1) return 5;
    if (wm->ext_caps(3, 17, 0x20540, &out) || out.hw || out.now_hw || out.now_sw || out.exact) return 5;
    for (u32 i = 0; i < sizeof(mpeg_caps) / sizeof(mpeg_caps[0]); i++) {
        out = (GFX2_ExtCaps){11, 22, 33, 44};
        if (wm->ext_caps(3, 17, mpeg_caps[i], &out) != OS32_ERR_INVAL || !caps_unchanged(&out))
            return 6;
    }
    wm_out = NULL;
    return 0;
}

static struct layer_head cursor_head;
int cursor_layer_image(struct layer_head *h, u32 owner, u32 sid)
{
    return h == &cursor_head && owner == LEDGER_OWNER_GSHELL && sid == 42 ? 0 : -1;
}
int cursor_layer_move(struct layer_head *h, i32 x, i32 y)
{
    return h == &cursor_head && x == -7 && y == 19 ? 0 : -1;
}
int cursor_layer_show(struct layer_head *h, u32 show)
{
    return h == &cursor_head && show == 1 ? 0 : -1;
}

static int wm_probe(void)
{
    shell_service_publish((u32)__start_wm_shell_text,
                          (u32)(__stop_wm_shell_text - __start_wm_shell_text));
    if (get_wm_table() || !wm || wm->version != 1 || wm->size != sizeof(*wm)) return 10;
    u8 mono[8] = {0};
    GFX2_Op op = {.op=GFX2_OP_SET_PATTERN, .data=(u32)mono};
    u32 how = 99, done = 99, fence = 99;
    ring3_in_syscall = 1;
    ring3_wm_depth = 1;
    gfx2_adapters[3].head[0].binding.layers = &cursor_head;
    if (wm->cursor_image(3, 0, 42) || wm->cursor_move(3, 0, -7, 19) ||
        wm->cursor_show(3, 0, 1)) return 26;
    gfx2_adapters[3].head[0].binding.layers = NULL;
    if (wm->check_actual(3,17,&op,&how) || how != GFX2_HOW_SW ||
        wm->submit(3,NULL,0,17,&done,&fence) || done || fence) return 80;
    ring3_wm_depth = 0;
    how = done = fence = 99;
    if (wm->check_actual(3,17,&op,&how) != OS32_ERR_INVAL || how != 99 ||
        wm->submit(3,NULL,0,17,&done,&fence) != OS32_ERR_INVAL ||
        done != 99 || fence != 99) return 81;
    ring3_in_syscall = 0;
    u32 color = 0x0908f7, before, after[2];
    if (wm->palette_get(3, 1, 1, &before) ||
        wm->palette_replace(3, 0, &color) != OS32_ERR_INVAL ||
        wm->palette_replace(3, 1, NULL) != OS32_ERR_INVAL || palette_calls ||
        wm->palette_replace(3, 1, &color) || palette_calls ||
        wm->palette_get(3, 0, 2, after) || after[0] != color || after[1] != before ||
        dac[0].r || dac[0].g || dac[0].b != 15 ||
        palette_get_all()[0].r || palette_get_all()[0].g || palette_get_all()[0].b != 15)
        return 24;
    gfx2_adapters[3].provider = &wired_provider;
    device.native_provider = &device;
    if (wm->palette_replace(3, 1, &color) || palette_calls != 1 ||
        palette_first || palette_count != 1 || palette_color != 0x1100ff ||
        dac[0].r != 1 || dac[0].g || dac[0].b != 15 ||
        palette_get_all()[0].r != 1 || palette_get_all()[0].g || palette_get_all()[0].b != 15 ||
        wm->palette_get(3, 0, 2, after) || after[0] != 0x1100ff || after[1] != before)
        return 25;
    device.native_provider = NULL;
    color = 0xff0000;
    if (wm->palette_replace(3, 1, &color) != OS32_ERR_INVAL ||
        wm->palette_get(3, 0, 1, after) || after[0] != 0x1100ff ||
        palette_get_all()[0].r != 1 || palette_get_all()[0].g || palette_get_all()[0].b != 15)
        return 25;
    gfx2_adapters[3].provider = &legacy_provider;
    if (readback_probe(1,1)) return 82;
    int rc = wm_video_lengths();
    if (rc) return rc;
    if (call_from_shell(1) || call_outside_shell(0)) return 11;
    shell.cpl3 = 1;
    if (call_from_shell(0)) return 12;
    shell.cpl3 = 0;
    owner = APP_ID_SHELL + 1;
    if (call_from_shell(0)) return 12;
    owner = GUI_SHELL_OWNER;
    ring3_in_syscall = 1;
    if (call_from_shell(0)) return 12;
    current = owner = APP_ID_SHELL + 1;
    ring3_wm_depth = 1;
    if (call_outside_shell(0)) return 13; /* No generation mark. */
    shell_service_wm_mark();
    if (readback_probe(1,1)) return 82;
    wm_header = &payload;
    available = sizeof(payload.m);
    pixel = 0x40;
    if (wm->extended(3,17,&payload.h) || pixel != 0x47) return 14;
    struct gfx2_surf saved = target;
    bind_draw();
    pixel = 0x40;
    if (wm->extended(3,17,&payload.h) || pixel != 0x47 || draw_dirty != 0x80 ||
        native_calls != 5 || tile_allocs) return 14;
    target = saved;
    gfx2_adapters[3].head[0].binding = (struct gfx2_binding){0};
    --available;
    if (wm->extended(3,17,&payload.h) != OS32_ERR_INVAL || pixel != 0x47) return 14;
    payload.c = (GFX2_Composite){.h={2,sizeof(payload.c)}, .dst=1, .src_kind=GFX2_SRC_SOLID,
        .solid=0xab000000,.rule=GFX2_RULE_SRC,.w=1,.hgt=1};
    available = sizeof(payload.c);
    if (wm->extended(3,17,&payload.h) || pixel != 0xab) return 14;
    --payload.h.bytes;
    if (wm->extended(3,17,&payload.h) != OS32_ERR_INVAL) return 14;
    ++payload.h.bytes; --available;
    if (wm->extended(3,17,&payload.h) != OS32_ERR_INVAL || pixel != 0xab) return 14;
    wm_header = NULL;
    if (call_outside_shell(1)) return 14; /* Handler entered from a syscall. */
    ring3_in_syscall = 0;
    if (call_outside_shell(1)) return 15; /* Pump. */
    shell_service_retire();
    if (call_outside_shell(0)) return 16;
    shell_service_publish((u32)__start_wm_shell_text,
                          (u32)(__stop_wm_shell_text - __start_wm_shell_text));
    if (call_outside_shell(0)) return 17; /* Previous generation's mark. */
    return 0;
}
int kapi_osri_show(const char *p, u32 duration)
{
    osri_path = p;
    osri_duration = duration;
    osri_calls++;
    return OS32_ERR_IO;
}

static KernelAPI table;
static int initialize(KernelAPI *kapi)
{

#include "exec_kapi_init.inc"
#include "slot_addresses.inc"
    return 0;
}

static int extended(int query, u32 code)
{
#ifdef __PPC__
    struct ppc_frame frame = {0};
    struct arch_syscall call = {.native = &frame};
    struct kapi_arg_source src;
    struct kapi_values values;
    frame.gpr[0] = query ? KAPI_SLOT_GFX2_EXT_CAPS : KAPI_SLOT_GFX2_EXTENDED;
    frame.gpr[3] = 3;
    frame.gpr[4] = 17;
    frame.gpr[5] = query ? code : (u32)&payload.h;
    frame.gpr[6] = (u32)&slot_caps;
    arch_kapi_source(&src, &call);
    unsigned count = query ? 4 : 3;
    if (!arch_kapi_read_block(&src, 0, count, &values)) return 99;
    return arch_kapi_invoke(query ? (void *)table.gfx2_ext_caps : (void *)table.gfx2_extended,
                            &values, count);
#else
    return query ? table.gfx2_ext_caps(3, 17, code, &slot_caps) : table.gfx2_extended(3, 17, &payload.h);
#endif
}

int probe(void)
{
    gfx2_adapters[3] = (struct gfx2_adapter){.index = 3, .v1 = &device, .be = &gfx2_v1_shim,
                                           .provider = &legacy_provider,
                                           .ctx = &gfx2_adapters[3], .gen = 17,
                                           .flags = GFX2_AF_ACTIVE, .heads = 1};
    int init_rc = initialize(&table);
    if (init_rc) return init_rc;
    if (table.gfx2_surface_free_ref(1, 2, 3, 4, &gone_words[1]) != OS32_ERR_STALE ||
        gone_words[0] != 0x12345678 || gone_words[1] != 1 || gone_words[2] != 0x87654321) return 1;
    target = (struct gfx2_surf){.sid=1, .gen=4, .adapter=3, .alloc_ag=16,
                               .state=GFX2_ST_IDLE, .scan_ref=1};
    if (table.gfx2_surface_free_ref(3, 17, 1, 4, &gone_words[1]) != OS32_ERR_STALE ||
        gone_words[0] != 0x12345678 || gone_words[1] || gone_words[2] != 0x87654321 ||
        target.state != GFX2_ST_IDLE) return 1;
    gone_words[1] = ~0u;
    if (table.gfx2_surface_free_ref(3, 16, 1, 4, &gone_words[1]) ||
        gone_words[0] != 0x12345678 || gone_words[1] != 1 || gone_words[2] != 0x87654321 ||
        target.state != GFX2_ST_CLOSING) return 1;
    target = (struct gfx2_surf){0};
    if (table.gfx2_display_enter(0, words, words + 1) != 0 ||
        words[0] != 3 || words[1] != 17) return 2;
    if (table.gfx2_display_enter(0, words, words) != OS32_ERR_INVAL) return 3;
    if (table.gfx2_display_leave(3) != 0) return 18;
    words[0] = 0xcafebabe; words[1] = 0x1234abcd;
    if (table.gfx2_palette_get(0, 17, 2, words) != OS32_ERR_INVAL ||
        words[0] != 0xcafebabe || words[1] != 0x1234abcd) return 19;
    const __typeof__(session) saved_session = session;
    if (table.gfx2_session_info(0, &session.value) != OS32_ERR_INVAL ||
        __builtin_memcmp(&session, &saved_session, sizeof(session))) return 20;
    if (table.osri_show(path, 0x87654321) != OS32_ERR_IO || osri_calls != 1 ||
        osri_path != path || osri_duration != 0x87654321) return 21;
    if (table.gfx2_check_actual(3, 17, &shape, words) != OS32_ERR_INVAL ||
        words[0] != 0xcafebabe || words[1] != 0x1234abcd) return 22;
    if (table.gfx2_present_draw(3, 1, -7, 11, 13, 17) != OS32_ERR_INVAL) return 23;
    const u32 lengths[] = {0, 7, 8, 9, 15, 16, 17, 67, 68, 69, 87, 88, 89, 91, 92, 93, 95, 96, 97, 147, 148, 149, 339, 340, 341, U32_MAX};
    for (u32 code = 1; code <= 43; code++) {
        int fixed = code <= 7;
        u32 expected = code == 1 ? 92 : code == 2 ? 68 : code == 3 ? 96 :
                       code == 4 ? 88 : code == 5 ? 16 : code == 7 ? 148 : 8;
        for (u32 i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
            if (code == 3 || code == 7) video_payload(code);
            if (code == 4 || code == 5 || code == 43) available = 8;
            payload.h = (GFX2_ExtHeader){code, lengths[i]};
            int want = code > 2 && fixed && lengths[i] == expected ? OS32_ERR_NOSYS : OS32_ERR_INVAL;
            if ((code == 3 || code == 7) && lengths[i] == expected) want = OS32_ERR_STALE;
            if (code == 4 || code == 5 || code == 6) want = OS32_ERR_INVAL;
            reads = 0;
            if (extended(0, code) != want || (code == 6 && reads != 1)) return 4;
        }
        slot_caps = (GFX2_ExtCaps){11, 22, 33, 44};
        if (fixed || code == GFX2_EXT_LIST || code == GFX2_EXT_PAL_BLIT) {
            if (extended(1, code) || slot_caps.hw || slot_caps.now_hw || slot_caps.now_sw != (code <= 3 || code == 6 || code == 7 || code == GFX2_EXT_LIST) || slot_caps.exact != (code <= 3 || code == 6 || code == 7)) return 5;
        } else if (extended(1, code) != OS32_ERR_INVAL || !caps_unchanged(&slot_caps)) return 6;
    }
    if (extended(1, 0x20540) || slot_caps.hw || slot_caps.now_hw || slot_caps.now_sw || slot_caps.exact)
        return 5;
    for (u32 i = 0; i < sizeof(mpeg_caps) / sizeof(mpeg_caps[0]); i++) {
        slot_caps = (GFX2_ExtCaps){11, 22, 33, 44};
        if (extended(1, mpeg_caps[i]) != OS32_ERR_INVAL || !caps_unchanged(&slot_caps)) return 6;
    }
    target = (struct gfx2_surf){.sid=1,.adapter=3,.state=GFX2_ST_IDLE,.w=1,.h=1,.pitch=1,
        .fmt=GFX2_FMT_A8,.pool=GFX2_POOL_SYSMEM,.kva=&pixel,.owner=GFX2_OWNER_SCREEN,
        .flags=GFX2_SF_ALIAS,.role=GFX2_ROLE_CLIENT};
    payload.c = (GFX2_Composite){.h={2,sizeof(payload.c)},.dst=1,.src_kind=GFX2_SRC_SOLID,
        .solid=0xa1000000,.rule=GFX2_RULE_SRC,.w=1,.hgt=1};
    available = sizeof(payload.c);
    if (extended(0,2) || pixel != 0xa1) return 4;
    --available;
    if (extended(0,2) != OS32_ERR_INVAL || pixel != 0xa1) return 4;
    payload.m = (GFX2_MaskedRop){.h={1,sizeof(payload.m)}, .op={.op=GFX2_OP_FILL,
        .dst=1, .dw=1, .dh=1, .fg={.v=0x57}, .rop=GFX2_ROP_PATCOPY}, .planemask=0xf};
    available = sizeof(payload.m);
    pixel = 0xb3;
    if (extended(0,1) || pixel != 0xb7) return 4;
    available--;
    if (extended(0,1) != OS32_ERR_INVAL || pixel != 0xb7) return 4;
    ring3_in_syscall = 1;
    if (readback_probe(0,0) || readback_probe(0,1)) return 82;
    ring3_in_syscall = 0;
    return wm_probe();
}
