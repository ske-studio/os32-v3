#include "kdebug_measure.h"
#include "pc98.h"
#include "serial_diag.h"
#include "pegc.h"
#include "os32_gui_shared.h"
#include "memmap.h"
#include "../../../hal/gfx/gfx_dirty.h"
#include "gfx_hal.h"
#include "platform_display_fallback.h"
#include "pc98_video.h"
#include "../../../hal/gfx/v2/gfx2_int.h"
#include "display_restore.h"
#include "os32_kapi_shared.h"
#include "splash_raster.h"
#include "io.h"
#include "gfx_present_contract.h"

#ifdef KDEBUG_MEASURE
/* Compare with the last printed sample; a closed serial gate cannot consume it. */
void __attribute__((cold)) gfx_present_diag(void)
{
    static u32 previous;
    static u32 generation;
    if (g_backend != &gfx_backend_pegc || !gfx_init_gen || !bb_b || serial_gate_active()) return;
    volatile u8 *vram = P2V_IO(pegc_window_base());
    const u32 a = OS32_GUI_DIAG_P1_Y * PEGC_PITCH + OS32_GUI_DIAG_P1_X;
    const u32 b = OS32_GUI_DIAG_P2_Y * PEGC_PITCH + OS32_GUI_DIAG_P2_X;
    u32 sample = bb_b[a] | (u32)vram[a] << 8 |
                 (u32)bb_b[b] << 16 | (u32)vram[b] << 24;
    if (generation == gfx_init_gen && sample == previous) return;
    generation = gfx_init_gen; previous = sample;
    serial_puts_polled("[gfx] px n="); serial_diag_u32(gfx_counters.commits);
    for (u32 i = 0; i < 4; i++) {
        serial_puts_polled(i == 0 ? " a=" : i == 2 ? " b=" : "/");
        serial_diag_hex(sample & 255, 2); sample >>= 8;
    }
    serial_puts_polled("\r\n");
}
#endif

static void _flush_dirty_queue(void);
static void _merge_prev_dirty(void);
static void _flip_page(void);

/* ======================================================================== */
/*  ダーティレクタングルのVRAM転送 (VSYNC同期内等で呼ばれる)              */
/* ======================================================================== */
#ifdef GFX_MEASURE_DIAG
#include "sys.h"
static int s1_mode;
static u32 s1_flip;

static enum s1_method { RECT, UNION, GROUP, WORD, BYTE, PREV_GROUP, PREV_WORD, PREV_BYTE } method;
static struct {
    u32 compared, spans, prepare_us, compare_us, copy_us, transfer_at, transfer_us;
    int clock_error;
} cost;

static u32 s1_us(void)
{
    u32 lo = 0, hi;
    if (sys_time_now(&lo, &hi)) cost.clock_error = 1;
    return lo;
}

static int s1_timed(void)
{
    return s1_mode == GFX_S1_TIMING || s1_mode == GFX_S1_BREAKDOWN;
}

/* Classify each candidate byte as previous-only (1) or current (2). */
static void mark_row(u8 *row, const DirtyRectQueue *q, int y, int tag)
{
    for (int i = 0; i < q->count; i++) {
        const GFX_Rect *r = gfx_dirty_at(q, i);
        if (y >= r->y && y < r->y + r->h)
            for (int x = r->x / 8; x < (r->x + r->w) / 8; x++) row[x] = tag;
    }
}

static void s1_copy_rows(u8 *dst[], u32 stored[])
{
    u8 *src[] = {bb_b, bb_r, bb_g, bb_i};
    int grain = method == BYTE || method == PREV_BYTE ? 1 : 2;
    const int detail = s1_mode == GFX_S1_BREAKDOWN;
    for (int y = 0; y < gfx_current_height; y++) {
        u32 start = detail ? s1_us() : 0;
        u8 candidate[GFX_BPL] = {0}, mask[GFX_BPL] = {0};
        mark_row(candidate, &prev_dirty, y, 1);
        mark_row(candidate, &dirty_queue, y, 2);
        int from = y * GFX_BPL;
        int to = (y + vram_scroll_y) % gfx_current_height * GFX_BPL;
        u32 compared_at = detail ? s1_us() : 0;
        if (detail) cost.prepare_us += compared_at - start;
        for (int x = 0; x < GFX_BPL; x += grain) {
            if (!candidate[x]) continue;
            int planes = 15;
            if (method != UNION && !(method >= PREV_GROUP && candidate[x] == 2)) {
                planes = 0;
                for (int p = 0; p < 4; p++) {
                    volatile u8 *v = dst[p] + to + x;
                    u8 *r = src[p] + from + x;
                    int diff = grain == 1 ? *v != *r :
                        *(volatile u16 *)v != *(const u16 *)r;
                    if (diff) planes |= 1 << p;
                }
                if (s1_mode) cost.compared += grain * 4;
                if (planes && (method == GROUP || method == PREV_GROUP)) planes = 15;
            }
            mask[x] = planes;
            if (grain == 2) mask[x+1] = planes;
        }
        u32 scan_at = detail ? s1_us() : 0;
        if (detail) {
            if (method == UNION) cost.prepare_us += scan_at - compared_at;
            else cost.compare_us += scan_at - compared_at;
        }
        for (int p = 0; p < 4; p++) {
            for (int x = 0; x < GFX_BPL;) {
                if (!(mask[x] & (1 << p))) { x++; continue; }
                int first = x;
                do { x++; } while (x < GFX_BPL && (mask[x] & (1 << p)));
                int n = x - first;
                u32 copy_at = detail ? s1_us() : 0;
                if (grain == 2) _memcpy_w(dst[p]+to+first, src[p]+from+first, n/2);
                else for (int k = first; k < x; k++)
                    *(volatile u8 *)(dst[p]+to+k) = src[p][from+k];
                if (detail) {
                    cost.prepare_us += copy_at - scan_at;
                    scan_at = s1_us();
                    cost.copy_us += scan_at - copy_at;
                }
                stored[p] += n;
                if (s1_mode) cost.spans++;
            }
        }
        if (detail) cost.prepare_us += s1_us() - scan_at;
    }
    for (int p = 0; p < 4; p++) gfx_counters.present_bytes += stored[p];
}

static void trace_bank(int kind, int page)
{
    GFX_TRACE(kind, gfx_counters.commits, gfx_display_page, vram_scroll_y,
              GFX_WIDTH, gfx_current_height, s1_flip, page);
}

int platform_gfx_s1_session(int mode)
{
    if (mode && (!gfx_flip_enabled || g_backend != &gfx_backend_pc98)) return -1;
    if (!mode && s1_mode) {
        serial_puts_polled("S1 done ");
        serial_diag_u32(s1_flip);
        serial_puts_polled(" ");
        serial_diag_u32(gfx_counters.commits);
        serial_puts_polled("\r\n");
    }
    method = mode >> 8;
    s1_mode = mode & 255;
    if (!s1_mode) return 0;
    s1_flip = 0;
    trace_bank(GFX_S1_VISIBLE, gfx_display_page);
    trace_bank(GFX_S1_HIDDEN, gfx_display_page ^ 1);
    return s1_mode;
}

static void trace_planar_input(void)
{
    if (!kdebug.ops.dbg_call) return;
    GFX_TRACE(GFX_TRACE_FRAME, gfx_counters.commits, 0, 0, 0, 0, 0, 0);
    for (int previous = 0; previous <= !!gfx_flip_enabled; previous++) {
        const DirtyRectQueue *q = previous ? &prev_dirty : &dirty_queue;
        for (int i = 0; i < q->count; i++) {
            const GFX_Rect *r = gfx_dirty_at(q, i);
            GFX_TRACE(previous ? GFX_TRACE_PREVIOUS : GFX_TRACE_PRESENT,
                      gfx_counters.commits, r->x, r->y, r->w, r->h, 0, 0);
        }
    }
}

#else
#define trace_planar_input() ((void)0)
#endif

static void _flush_dirty_queue(void)
{
    int i, row;
    /* 表示メモリの 4 プレーンの番地は platform の provider が持つ (第 5 段 B6)。 */
    u8 *vb_base = display_planar_plane(0);
    u8 *vr_base = display_planar_plane(1);
    u8 *vg_base = display_planar_plane(2);
    u8 *vi_base = display_planar_plane(3);

#ifdef GFX_MEASURE_DIAG
    u32 stored[GVRAM_PLANES] = {0};
    const int target_page = gfx_flip_enabled ? gfx_display_page ^ 1 : 0;
    const u32 bytes_before = gfx_counters.present_bytes;
    const GFX_Rect screen = {0, 0, GFX_WIDTH, gfx_current_height};
    int full = dirty_queue.count && gfx_trace_present_policy(0) == GFX_TRACE_REDRAW;
    int count = full ? 1 : dirty_queue.count;
    if (method && gfx_flip_enabled) {
        u8 *planes[] = {vb_base, vr_base, vg_base, vi_base};
        s1_copy_rows(planes, stored);
        count = 0;
    }
    for (i = 0; i < count; i++) {
        const GFX_Rect *r = full ? &screen : gfx_dirty_at(&dirty_queue, i);
#else
    for (i = 0; i < dirty_queue.count; i++) {
        const GFX_Rect *r = gfx_dirty_at(&dirty_queue, i);
#endif
        int byte_x = r->x >> GVRAM_PIXELS_PER_BYTE_SHIFT;           /* 横は何バイト目か */
        int byte_w = r->w >> GVRAM_PIXELS_PER_BYTE_SHIFT;           /* 横幅のバイト数 */
        int words  = byte_w >> 1;         /* 16bit転送するワード数 */
        int physical_y;
        unsigned long phys_off, base_off;

        if (words <= 0) continue;

        /* 実 VRAM 書き込み量を数える (レビュー ⑦)。1 行 = words ワード ×2B ×4 プレーン、
         * ×r->h 行。ステイルページのマージ (prev_dirty) 分もここで正しく積まれる。 */
        KDEBUG_ACCOUNT(gfx_counters.present_bytes += (u32)words * 2u * GVRAM_PLANES * (u32)r->h);

        physical_y = (r->y + vram_scroll_y) % gfx_current_height;
#ifdef GFX_MEASURE_DIAG
        if (s1_mode == GFX_S1_PIXELS || s1_mode == GFX_S1_REFERENCE)
            GFX_TRACE(GFX_S1_COPY_RECT, gfx_counters.commits, byte_x * 8, physical_y,
                      words * 16, r->h, 0, target_page);
#endif
        phys_off = (unsigned long)physical_y * GFX_BPL + byte_x;
        base_off = (unsigned long)r->y * GFX_BPL + byte_x;

        for (row = 0; row < r->h; row++) {
#ifdef GFX_MEASURE_DIAG
            u32 copy_at = s1_mode == GFX_S1_BREAKDOWN ? s1_us() : 0;
#endif
            _memcpy_w(vb_base + phys_off, bb_b + base_off, words);
            _memcpy_w(vr_base + phys_off, bb_r + base_off, words);
            _memcpy_w(vg_base + phys_off, bb_g + base_off, words);
            _memcpy_w(vi_base + phys_off, bb_i + base_off, words);

#ifdef GFX_MEASURE_DIAG
            if (s1_mode == GFX_S1_BREAKDOWN) cost.copy_us += s1_us() - copy_at;
            if (s1_mode) cost.spans += GVRAM_PLANES;
            for (int plane = 0; plane < GVRAM_PLANES; plane++)
                stored[plane] += words * 2U;
#endif
            base_off += GFX_BPL;
            phys_off += GFX_BPL;
            physical_y++;
            if (physical_y >= gfx_current_height) {
                physical_y = 0;
                phys_off = byte_x;
            }
        }
    }
#ifdef GFX_MEASURE_DIAG
    if (s1_timed() && gfx_flip_enabled) {
        cost.transfer_us = s1_us() - cost.transfer_at;
        if (s1_mode == GFX_S1_BREAKDOWN && method == RECT)
            cost.prepare_us = cost.transfer_us - cost.copy_us;
    }
#endif
    GFX_TRACE(GFX_S1_PLANE_TOTALS, gfx_counters.commits, stored[0], stored[1],
              stored[2], stored[3], 0, target_page);
    GFX_TRACE(GFX_TRACE_FLIP, gfx_counters.commits, 0, vram_scroll_y,
              GFX_WIDTH, gfx_current_height, gfx_counters.present_bytes - bytes_before, gfx_flip_enabled ? gfx_display_page ^ 1 : 0);
    dirty_queue.count = 0;
}

static void _merge_prev_dirty(void)
{
#ifdef GFX_MEASURE_DIAG
    if (s1_mode) {
        cost = (typeof(cost)){0};
        s1_flip++;
        trace_bank(GFX_S1_PRE, gfx_display_page ^ 1);
    }
    if (s1_timed()) cost.transfer_at = s1_us();
    if (method != RECT) return;
#endif
    gfx_dirty_merge(&dirty_queue, &prev_dirty, GFX_WIDTH, gfx_current_height);
}

/* ======================================================================== */
/*  ページ切替: 表示ページと描画ページを入れ替える (~3µs)              */
/* ======================================================================== */
static void _flip_page(void)
{
#ifdef GFX_MEASURE_DIAG
    int timed = s1_timed();
    u32 start = timed ? s1_us() : 0;
#endif
    (void)v1_bridge_begin(GFX2_ROLE_DISPLAY, GFX2_CPU_R);
    gfx_display_page ^= 1;
    display_flip_pages(gfx_display_page, gfx_display_page ^ 1);
#ifdef GFX_MEASURE_DIAG
    u32 switched = timed ? s1_us() : 0;
    if (s1_mode) trace_bank(GFX_S1_POST, gfx_display_page);
    u32 bridge = timed ? s1_us() : 0;
#endif
    v1_bridge_end(GFX2_ROLE_DISPLAY, GFX2_CPU_R, 0);
#ifdef GFX_MEASURE_DIAG
    if (s1_mode) {
        u32 flip_us = timed ? switched - start + (s1_us() - bridge) : 0;
        GFX_TRACE(GFX_S1_COST, gfx_counters.commits, cost.compared, cost.spans,
                  cost.prepare_us, cost.compare_us, cost.copy_us, gfx_display_page);
        GFX_TRACE(GFX_S1_TIME, gfx_counters.commits, method, cost.clock_error,
                  s1_mode, 0, cost.transfer_us, flip_us);
    }
#endif
    KDEBUG_ACCOUNT(gfx_counters.io_accesses += 2);   /* OUT ×2 (表示ページ + 描画ページ) */
}

void gfx_planar_present_dirty(int sync)
{

    if (gfx_flip_enabled) {
        DirtyRectQueue snapshot;
        if (dirty_queue.count == 0 && prev_dirty.count == 0) return;
        trace_planar_input();
        gfx_counters.commits++;
        /* 今フレームのオリジナルdirtyを保存 (マージ前) */
        snapshot = dirty_queue;
        _merge_prev_dirty();
        _flush_dirty_queue();
        prev_dirty = snapshot;
        _flip_page();
    } else {
        if (dirty_queue.count == 0) return;
        trace_planar_input();
        gfx_counters.commits++;
        if (sync) {
            /* VSYNC期間になるまで待つ */
            display_wait_vsync();
        }
        _flush_dirty_queue();
    }
}

void gfx_planar_present_raster(GFX_RasterPalTable *table)
{
    trace_planar_input();
    gfx_counters.commits++;
    if (gfx_flip_enabled) {
        if (dirty_queue.count > 0 || prev_dirty.count > 0) {
            DirtyRectQueue snapshot = dirty_queue;
            _merge_prev_dirty();
            _flush_dirty_queue();
            prev_dirty = snapshot;
            _flip_page();
        }
    } else {
        _flush_dirty_queue();
    }

    (void)pc98_splash_raster_table(pc98_splash_raster_state(), table);
}
