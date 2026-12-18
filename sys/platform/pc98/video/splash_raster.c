/* Shared PC98 palette player. No framebuffer, filesystem or relative delays.
 * I/O reference: FreeBSD releng/10.4 sys/pc98/cbus/gdc.c:655,685,831
 * (BSD-3-Clause); hardware/phase derivation: RASTER_SPLASH_DESIGN sections 2/5. */
#include "splash_raster.h"
#include "../../../hal/gfx/pc98_display.h"
#include "gfx_osri.h"
#include "palette.h"
#include "display_restore.h"
#include "io.h"
#include "pc98.h"
#include "pegc.h"
#include "sys.h"

#ifdef KDEBUG_MEASURE
#include "kdebug_measure.h"
#include "kernel_tick.h"
#include "serial_diag.h"
#include "tsc_clock.h"
#endif

#define MEASURE_PERIODS 8u
#define POLL_LIMIT 1000000u
#define PERCENT 100u
#define PERIOD_TOLERANCE 1u

static struct SplashRaster raster;
static const u8 sync_24[] = PEGC_GDC_MSYNC_400;
static const u8 sync_31[] = PEGC_GDC_MSYNC_400_31K;

#ifdef SPLASH_RASTER_DIAG
#define DIAG_EVENTS 128u /* Local: first N planned colors per frame. */
static struct SplashRasterEventDiag diag_events[DIAG_EVENTS];
static struct SplashRasterDiag diag = { .capacity = DIAG_EVENTS, .events = diag_events };
static unsigned long long diag_closed, diag_origin;
static int diag_resolved;

static unsigned long long diag_now(void)
{
    u32 lo, hi;
    if (sys_time_now(&lo, &hi)) { diag.clock_errors++; return 0; }
    return ((unsigned long long)hi << BITS_PER_U32) | lo;
}
static void diag_reset(void)
{
    diag_origin = 0; diag_resolved = 0;
    diag = (struct SplashRasterDiag){ .capacity = DIAG_EVENTS, .events = diag_events };
    for (u32 i = 0; i < DIAG_EVENTS; i++)
        diag_events[i] = (struct SplashRasterEventDiag){0};
}
static void diag_plan(u32 i, u32 line, u32 index, unsigned long long target)
{
    if (i >= DIAG_EVENTS) { diag.overflow++; return; }
    diag_events[i].target_us = target;
    diag_events[i].line = line;
    diag_events[i].index = index;
    if (diag.count <= i) diag.count = i + 1;
}
static void diag_close(void) { diag_closed = diag_now(); }
static void diag_open(void)
{
    unsigned long long end = diag_now();
    if (!diag_closed || end < diag_closed) { diag.clock_errors++; return; }
    unsigned long long span = end - diag_closed;
    diag.if0_total_us += span;
    if (span > diag.if0_max_us) diag.if0_max_us = span;
}
static void diag_event_begin(u32 i)
{
    if (i < DIAG_EVENTS) diag_events[i].begin_us = diag_now();
}
static void diag_event_end(u32 i)
{
    if (i < DIAG_EVENTS) {
        diag_events[i].end_us = diag_now();
        diag_events[i].applied = 1;
    }
}
const struct SplashRasterDiag *pc98_splash_raster_diag(void)
{
    /* Resolve precomputed offsets after playback, outside the measured scan. */
    if (!diag_resolved) {
        for (u32 i = 0; i < diag.count; i++)
            if (diag_events[i].line) diag_events[i].target_us += diag_origin;
        diag_resolved = 1;
    }
    return &diag;
}
#define DIAG(call) do { call; } while (0)
#else
#define DIAG(call) do { } while (0)
#endif

static int result(struct SplashRaster *s, int rc)
{
    DIAG(diag.late = s->late; diag.dropped = s->dropped; diag.unapplied = s->unapplied);
    s->last_result = rc;
    return rc;
}

static int now_us(unsigned long long *t)
{
    u32 lo, hi;
    if (sys_time_now(&lo, &hi)) return SPLASH_RASTER_NO_SYNC;
    *t = ((unsigned long long)hi << BITS_PER_U32) | lo;
    return 0;
}

static u32 lines_us(const struct SplashRaster *s, u32 lines)
{
    /* At most 434 * 100000, well within u32. */
    return lines * s->line_num_us / s->line_den;
}

typedef unsigned long long TimeUs;
enum { WINDOW_MISSED = 1 };

/* lower bounds the last low sample even across an interrupt before IN. */
static int wait_bit(u32 bit, int high, TimeUs deadline, TimeUs *stamp, TimeUs *lower)
{
    for (u32 poll = 0; poll < POLL_LIMIT; ++poll) {
        TimeUs prev = *stamp;
        u32 status = inp(GDC_GFX_STAT);
        if (now_us(stamp) || *stamp < prev) return SPLASH_RASTER_NO_SYNC;
        if (*stamp > deadline) return WINDOW_MISSED;
        int level = !!(status & bit);
        if (lower && !level) *lower = prev;
        if (level == high) return 0;
        if (*stamp == deadline) break;
    }
    return WINDOW_MISSED;
}

static int wait_until(TimeUs target, TimeUs *stamp)
{
    for (u32 poll = 0; *stamp < target; ++poll) {
        TimeUs prev = *stamp;
        if (poll == POLL_LIMIT || now_us(stamp) || *stamp < prev)
            return SPLASH_RASTER_NO_SYNC;
    }
    return 0;
}

static int new_vsync(TimeUs *rise, TimeUs *lower)
{
    if (now_us(rise)) return SPLASH_RASTER_NO_SYNC;
    TimeUs deadline = *rise + SPLASH_RASTER_SYNC_TIMEOUT_US;
    if (wait_bit(GDC_STAT_VSYNC, 0, deadline, rise, lower)) return SPLASH_RASTER_NO_SYNC;
    return wait_bit(GDC_STAT_VSYNC, 1, deadline, rise, lower) ? SPLASH_RASTER_NO_SYNC : 0;
}

void pc98_splash_raster_reset(void)
{
    raster = (struct SplashRaster){0};
    DIAG(diag_reset());
}

struct SplashRaster *pc98_splash_raster_state(void)
{
    if (!raster.checked) pc98_splash_raster_begin(&raster);
    return &raster;
}

int pc98_splash_raster_begin(struct SplashRaster *s)
{
    unsigned long long first, rise, fall, high = 0, measured, expected, delta;
    const u8 *sync;
    if (s->checked) return s->last_result;
    if (!_irq_enabled()) return result(s, SPLASH_RASTER_NO_SYNC);
    s->checked = 1;
    s->dynamic_ok = 0;
    s->mode = (inp(PEGC_HSYNC_PORT) & PEGC_HSYNC_READ_HF) ?
              SPLASH_RASTER_31K : SPLASH_RASTER_24K;
    s->line_num_us = SPLASH_RASTER_LINE_NUM_US;
    s->line_den = s->mode == SPLASH_RASTER_31K ?
                  SPLASH_RASTER_31K_DEN : SPLASH_RASTER_24K_DEN;
    sync = s->mode == SPLASH_RASTER_31K ? sync_31 : sync_24;
    s->vs_lines = (sync[2] >> 5) | ((sync[3] & 3) << 3);
    s->vbp_lines = sync[7] >> 2;
    s->total_lines = sync[6] + ((sync[7] & 3) << BITS_PER_BYTE) +
                     sync[5] + s->vs_lines + s->vbp_lines;
    if (new_vsync(&first, NULL))
        return result(s, SPLASH_RASTER_NO_SYNC);
    rise = first;
    for (u32 i = 0; i < MEASURE_PERIODS; i++) {
        fall = rise;
        if (wait_bit(GDC_STAT_VSYNC, 0, rise + SPLASH_RASTER_SYNC_TIMEOUT_US, &fall, NULL))
            return result(s, SPLASH_RASTER_NO_SYNC);
        high += fall - rise;
        rise = fall;
        if (wait_bit(GDC_STAT_VSYNC, 1, fall + SPLASH_RASTER_SYNC_TIMEOUT_US, &rise, NULL))
            return result(s, SPLASH_RASTER_NO_SYNC);
    }
    measured = (rise - first) * s->line_den;
    expected = (unsigned long long)MEASURE_PERIODS * s->total_lines * s->line_num_us;
    delta = measured > expected ? measured - expected : expected - measured;
    if (delta * PERCENT > expected * PERIOD_TOLERANCE)
        return result(s, SPLASH_RASTER_OK);
    s->high_us = (high + MEASURE_PERIODS - 1) / MEASURE_PERIODS;
    measured = high * s->line_den;
    expected = (unsigned long long)MEASURE_PERIODS *
               (s->total_lines - SPLASH_RASTER_VISIBLE_LINES) * s->line_num_us;
    delta = measured > expected ? measured - expected : expected - measured;
    if (delta <= (unsigned long long)MEASURE_PERIODS * s->line_num_us) {
        s->active0_lines = 0;
    } else {
        expected = (unsigned long long)MEASURE_PERIODS * s->vs_lines * s->line_num_us;
        delta = measured > expected ? measured - expected : expected - measured;
        if (delta > (unsigned long long)MEASURE_PERIODS * s->line_num_us)
            return result(s, SPLASH_RASTER_OK);
        s->active0_lines = s->vbp_lines;
    }
    s->dynamic_ok = 1;
    return result(s, SPLASH_RASTER_OK);
}

int pc98_splash_raster_frame(struct SplashRaster *s, const struct OsriImage *image)
{
    unsigned long long rise;
    if (!image || image->count || new_vsync(&rise, NULL))
        return result(s, SPLASH_RASTER_NO_SYNC);
    DIAG(diag_reset());
    /* Fixed palette is independent of dynamic mode/phase qualification. */
    for (u32 i = 0; i < OSRI_COLORS; i++) {
        u16 rgb = image->pal[i];
        DIAG(diag_plan(i, 0, i, rise); diag_event_begin(i));
        display_palette4_write(i, rgb >> 8, rgb >> 4, rgb);
        DIAG(diag_event_end(i));
    }
    s->frame++;
    return result(s, SPLASH_RASTER_OK);
}

enum { GREEN = 1, RED = 2, BLUE = 4 };
struct Change {
    u32 offset;
    u16 rgb;
    u8 index, mask;
};
/* One foreground call owns this scratch space through finish(). */
static struct Change plan[PC98_ROW_MAX];
#ifdef SPLASH_RASTER_DIAG
static u8 original[PC98_ROW_MAX];
#endif

static u16 packed(u8 r, u8 g, u8 b)
{
    return ((r & 15) << 8) | ((g & 15) << 4) | (b & 15);
}

static u16 base_color(const u32 *rgb, u8 index)
{
    if (rgb) {
        u32 v = rgb[index];
        return packed((u8)(v >> 16) / 17, (u8)(v >> 8) / 17, (u8)v / 17);
    }
    u8 r, g, b;
    palette_get(index, &r, &g, &b);
    return packed(r, g, b);
}

static struct Change difference(u8 index, u16 old, u16 rgb)
{
    u16 d = old ^ rgb;
    u8 mask = (d & 0x0f0 ? GREEN : 0) | (d & 0xf00 ? RED : 0) | (d & 0x00f ? BLUE : 0);
    return (struct Change){0, rgb, index, mask};
}

static inline void emit(const struct Change *c)
{
    outp(PAL_IDX_PORT, c->index);
    if (c->mask & GREEN) outp(PAL_G_PORT, (c->rgb >> 4) & 15);
    if (c->mask & RED) outp(PAL_R_PORT, c->rgb >> 8);
    if (c->mask & BLUE) outp(PAL_B_PORT, c->rgb & 15);
}

/* Keep physical lines until the first measurement has succeeded. */
static int prepare(const PC98Row *rows, const GFX_RasterPalTable *logo,
                   int count, const u32 *rgb)
{
    u16 current[OSRI_COLORS], seen = 0;
    int n = 0;
    u32 previous = 0;
    DIAG(diag_reset());
    for (int i = 0; i < count; ++i) {
        PC98Row e;
        if (logo) {
            const GFX_RasterPalEntry *p = &logo->entries[i];
            e = (PC98Row){p->line, p->pal_idx, p->r, p->g, p->b};
        } else {
            e = rows[i];
            if ((e.r | e.g | e.b) > 15) return -1;
        }
        if (e.line >= SPLASH_RASTER_VISIBLE_LINES || e.index >= OSRI_COLORS ||
            (i && e.line < previous + SPLASH_RASTER_MIN_GAP)) return -1;
        previous = e.line;
        DIAG(diag_plan(i, e.line, e.index, 0));
        if (!(seen & (1u << e.index))) {
            current[e.index] = base_color(rgb, e.index);
            seen |= 1u << e.index;
        }
        u16 next = packed(e.r, e.g, e.b);
        struct Change c = difference(e.index, current[e.index], next);
        if (!c.mask) continue;
        current[e.index] = next;
        c.offset = e.line;
        DIAG(original[n] = i);
        plan[n++] = c;
    }
    return n;
}

/* Reserve two lines and ceil(0.78 us per OUT), before taking CLI. */
static u32 allowance(const struct SplashRaster *s, const struct Change *list, int n, int capture)
{
    u32 outs = n;
    for (int i = 0; i < n; ++i) {
        u8 m = list[i].mask;
        outs += !!(m & GREEN) + !!(m & RED) + !!(m & BLUE);
    }
    u32 blank = s->active0_lines ? s->vs_lines + s->vbp_lines :
                                  s->total_lines - SPLASH_RASTER_VISIBLE_LINES;
    u32 span = lines_us(s, blank);
    if (capture) {
        u32 one = lines_us(s, 1);
        if (s->high_us <= one) return 0;
        if (span > s->high_us - one) span = s->high_us - one;
    }
    u32 cost = (outs * 78 + 99) / 100 + (2 * s->line_num_us + s->line_den - 1) / s->line_den;
    return span > cost ? span - cost : 0;
}

static int blank_write(const struct Change *list, int n, TimeUs deadline)
{
    TimeUs now;
    unsigned flags = irq_save();
    DIAG(diag_close());
    int rc = now_us(&now);
    if (!rc && now >= deadline) rc = WINDOW_MISSED;
    if (!rc) {
        DIAG(if (list == plan) diag_event_begin(0));
        for (int i = 0; i < n; ++i) emit(list + i);
        DIAG(if (list == plan) diag_event_end(0));
    }
    DIAG(diag_open());
    irq_restore(flags);
    return rc;
}

/* Only the applied prefix describes the DAC. Last write wins per index. */
static int finish(int applied, const u32 *rgb)
{
    struct Change restore[OSRI_COLORS];
    u16 seen = 0;
    int n = 0;
    while (applied) {
        const struct Change *c = &plan[--applied];
        u8 idx = c->index;
        if (seen & (1u << idx)) continue;
        seen |= 1u << idx;
        if (!rgb) {
            palette_shadow_set(idx, c->rgb >> 8, (c->rgb >> 4) & 15, c->rgb & 15);
            continue;
        }
        struct Change back = difference(idx, c->rgb, base_color(rgb, idx));
        if (back.mask) restore[n++] = back;
    }
    if (!n) return 0;
    u32 budget = allowance(&raster, restore, n, 0);
    TimeUs rise, lower;
    while (!new_vsync(&rise, &lower)) {
        int rc = blank_write(restore, n, lower + budget);
        if (!rc) return 0;
        if (rc < 0) break;
    }
    /* No usable sync: recover the static palette even on device failure. */
    unsigned flags = irq_save();
    for (int i = 0; i < n; ++i) emit(restore + i);
    irq_restore(flags);
    return SPLASH_RASTER_NO_SYNC;
}

static int write_zero(TimeUs deadline, int *applied)
{
    int rc = blank_write(plan, 1, deadline);
    if (!rc) *applied = 1;
    return rc;
}

static int play_table(struct SplashRaster *s, int n, int *applied)
{
    u32 one = lines_us(s, 1), two = lines_us(s, 2);
    u32 gap = (s->line_num_us + s->line_den - 1) / s->line_den;
    u32 half = (gap + 1) / 2;
    u32 end = lines_us(s, s->active0_lines + SPLASH_RASTER_VISIBLE_LINES);
    int zero = n && !plan[0].offset;
    u32 budget = zero ? allowance(s, plan, 1, !s->active0_lines && n > 1) : 0;
    for (int i = zero; i < n; ++i)
        plan[i].offset = lines_us(s, s->active0_lines + plan[i].offset);
#ifdef SPLASH_RASTER_DIAG
    for (u32 i = 0; i < diag.count; ++i)
        diag_events[i].target_us = lines_us(s, s->active0_lines + diag_events[i].line);
#endif
    TimeUs now, lower;
    if (new_vsync(&now, &lower)) return SPLASH_RASTER_NO_SYNC;
    s->frame++;
    TimeUs predicted = now + s->high_us;
    DIAG(diag_origin = predicted; if (diag.count && !diag_events[0].line) diag_events[0].target_us = now);
    if (!n) return 0;
    int rc;
    unsigned flags;
    if (zero && !s->active0_lines) {
        rc = write_zero(lower + budget, applied);
        if (rc || n == 1) goto stop;
    }
    if (wait_until(predicted - one, &now)) return SPLASH_RASTER_NO_SYNC;
    rc = WINDOW_MISSED;
    if (now >= predicted + half) goto stop;
    flags = irq_save();
    DIAG(diag_close());
    if (inp(GDC_GFX_STAT) & GDC_STAT_VSYNC)
        rc = wait_bit(GDC_STAT_VSYNC, 0, now + one, &now, NULL);
    DIAG(diag_open());
    irq_restore(flags);
    TimeUs fall = now;
    if (now_us(&now)) return SPLASH_RASTER_NO_SYNC;
    if (rc) goto stop;
    if (fall >= predicted + half) {
        rc = WINDOW_MISSED;
        goto stop;
    }
    DIAG(diag_origin = fall);
    TimeUs open = now + gap, visible_end = fall + end;
    if (zero && s->active0_lines) {
        if (wait_until(open, &now)) return SPLASH_RASTER_NO_SYNC;
        rc = write_zero(lower + budget, applied);
        if (rc || n == 1) goto stop;
        if (now_us(&now)) return SPLASH_RASTER_NO_SYNC;
        open = now + gap;
    }
    for (int i = *applied; i < n; ++i) {
        TimeUs target = fall + plan[i].offset, start = target - one;
        if (wait_until(start > open ? start : open, &now)) return SPLASH_RASTER_NO_SYNC;
        if (now >= visible_end) break;
        flags = irq_save();
        DIAG(diag_close());
        rc = now_us(&now);
        int entered = !rc && now < visible_end;
        if (entered) {
            TimeUs deadline = now + two;
            if (deadline > visible_end) deadline = visible_end;
            rc = wait_bit(GDC_STAT_HBLANK, 0, deadline, &now, NULL);
            if (!rc) rc = wait_bit(GDC_STAT_HBLANK, 1, deadline, &now, NULL);
            if (!rc && now < visible_end) {
                DIAG(diag_event_begin(original[i]));
                emit(&plan[i]);
                DIAG(diag_event_end(original[i]));
            }
        }
        DIAG(diag_open());
        irq_restore(flags);
        TimeUs edge = now;
        int error = now_us(&now);
        if (rc < 0) return rc;
        if (!rc && edge < visible_end) *applied = i + 1;
        if (error) return SPLASH_RASTER_NO_SYNC;
        if (entered && edge >= target) ++s->late;
        if (rc || edge >= visible_end) break;
        open = now + gap;
    }
    s->unapplied += n - *applied;
    return 0;
stop:
    if (rc <= 0) return rc;
    ++s->dropped;
    s->unapplied += n - *applied;
    return 0;
}

int pc98_splash_raster_table(struct SplashRaster *s, const GFX_RasterPalTable *t)
{
    if (!_irq_enabled() || !s->dynamic_ok || !t || t->count <= 0 || t->count > PC98_ROW_MAX)
        return result(s, SPLASH_RASTER_NO_SYNC);
    int n = prepare(NULL, t, t->count, NULL), applied = 0;
    if (n < 0) return result(s, SPLASH_RASTER_NO_SYNC);
    int rc = play_table(s, n, &applied);
    finish(applied, NULL);
    return result(s, rc);
}

int pc98_raster_play(const PC98Row *rows, u32 count, const u32 *rgb)
{
    int n = prepare(rows, NULL, count, rgb), applied = 0;
    if (n < 0) return OS32_ERR_INVAL;
    struct SplashRaster *s = &raster;
    if (!_irq_enabled()) {
        result(s, SPLASH_RASTER_NO_SYNC);
        return OS32_ERR_IO;
    }
    if (!s->dynamic_ok && s->last_result == SPLASH_RASTER_NO_SYNC) s->checked = 0;
    if (!s->checked && pc98_splash_raster_begin(s)) {
        s->checked = 0;
        return OS32_ERR_IO;
    }
    if (!s->dynamic_ok) return OS32_ERR_NOSYS;
#ifdef KDEBUG_MEASURE
    unsigned long long begin, end;
    int trace = kdebug_measure_running() && !serial_gate_active();
    u32 late = 0, dropped = 0, unapplied = 0, ticks = 0;
    int timed = trace && !now_us(&begin);
    if (trace) {
        late = s->late;
        dropped = s->dropped;
        unapplied = s->unapplied;
        ticks = tick_count;
    }
#endif
    int rc = result(s, play_table(s, n, &applied));
#ifdef KDEBUG_MEASURE
    timed = timed && !now_us(&end);
    if (trace) ticks = tick_count - ticks;
#endif
    int failed = finish(applied, rgb) || rc;
#ifdef KDEBUG_MEASURE
    if (trace) {
        serial_puts_polled("[raster] rc="); serial_diag_i32(rc);
        serial_puts_polled(" dropped="); serial_diag_u32(s->dropped - dropped);
        serial_puts_polled(" unapplied="); serial_diag_u32(s->unapplied - unapplied);
        serial_puts_polled(" late="); serial_diag_u32(s->late - late);
        serial_puts_polled(" high_us="); serial_diag_u32(s->high_us);
        serial_puts_polled(" tsc="); serial_diag_i32(pc98_tsc_ready());
        serial_puts_polled(" us=");
        if (timed) serial_diag_i32((int)(end - begin));
        else serial_puts_polled("?");
        serial_puts_polled(" ticks="); serial_diag_u32(ticks);
        serial_puts_polled(" io="); serial_diag_i32(failed);
        serial_puts_polled("\r\n");
    }
#endif
    return failed ? OS32_ERR_IO : 0;
}
