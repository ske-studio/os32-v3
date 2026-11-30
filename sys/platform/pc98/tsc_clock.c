#include "tsc_clock.h"
#include "platform_timer.h"
#include "pit.h"
#include "cpu.h"
#include "io.h"
#include "irq.h"
#include "io_work.h"
#include "io_policy.h"
#include "tick_clock.h"
#include "os32_kapi_shared.h"

#define TSC_WINDOW_US 200000u
#define TSC_WINDOW_MIN_US 180000u
#define TSC_WINDOW_MAX_US 220000u
#define TSC_BOOT_LIMIT_US 2000000u
#define TSC_MONITOR_US 1000000u
#define TSC_ENDPOINT_US 32u
#define TSC_MAX_L_US (2u * TSC_ENDPOINT_US + (550ULL * TSC_WINDOW_MAX_US + 999999u) / 1000000u)
/* Ten rejected one-second monitor windows bound loss of supervision (~10s).
 * Endpoint/read failures may retry sooner and reach this limit earlier. */
#define TSC_REJECT_LIMIT 10u
#define TSC_EPOCH_CYCLES 0x40000000u
#define TSC_WINDOWS 5u
#define TSC_ATTEMPTS 10u

enum tsc_state { TSC_OFF, TSC_CALIBRATING, TSC_READY, TSC_FAILED };
enum tsc_reject { REJECT_READ, REJECT_ORDER, REJECT_LENGTH, REJECT_COST,
                  REJECT_MISSING, REJECT_SPREAD, REJECT_SLOTS, REJECT_LIMIT };
static enum tsc_state state;
static u32 tsc_generation;
static struct tsc_epoch epoch;
static u32 epoch_fraction;
static unsigned long long last_us;
static volatile struct { u32 rejected[8], degraded, abnormal, missing, late, last_late_us; } diag;
struct endpoint { unsigned long long tsc, pit, cost; };
struct window { unsigned long long cycles, cost; u32 us; };
static struct endpoint start;
static struct window windows[TSC_WINDOWS];
static unsigned long long boot_start, next_monitor;
static u32 collected, attempts;
static volatile u32 next_work_ms;
static volatile int deadline_armed;
static int registered, have_start, work_started;
static u32 boot_ms, consecutive_rejects;

static unsigned long long rdtsc(void)
{
    u32 lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return ((unsigned long long)hi << 32) | lo;
}
static unsigned long long join(u32 lo, u32 hi)
{ return ((unsigned long long)hi << 32) | lo; }
static void reject(enum tsc_reject reason)
{
    diag.rejected[reason]++;
    diag.degraded = 1;
    diag.abnormal = 0;
    if (reason != REJECT_MISSING) diag.missing = 0;
    if (state == TSC_READY && ++consecutive_rejects >= TSC_REJECT_LIMIT) {
        ++tsc_generation;
        state = TSC_FAILED;
    }
}
int pc98_tsc_ready(void) { return state == TSC_READY; }
int pc98_tsc_rate(u32 *mult, u32 *shift, u32 *generation)
{
    unsigned int flags = irq_save();
    int rc = OS32_ERR_NOSYS;
    if (state == TSC_READY) {
        *mult = epoch.mult; *shift = epoch.shift; *generation = tsc_generation;
        rc = 0;
    }
    irq_restore(flags);
    return rc;
}

int pc98_tsc_read_us(u32 *lo, u32 *hi)
{
    unsigned int flags = irq_save();
    unsigned long long now, origin, delta, us;
    u32 fraction;
    if (state != TSC_READY) { irq_restore(flags); return OS32_ERR_NOSYS; }
    now = rdtsc(); origin = join(epoch.lo, epoch.hi);
    if (now < origin) { irq_restore(flags); return OS32_ERR_AGAIN; }
    delta = now - origin;
    us = join(epoch.us_lo, epoch.us_hi) +
         tsc_scale(delta, epoch.mult, epoch.shift, epoch_fraction, &fraction);
    if (us < last_us) us = last_us;
    last_us = us;
    if (delta >= TSC_EPOCH_CYCLES) {
        epoch.lo = (u32)now; epoch.hi = (u32)(now >> 32);
        epoch.us_lo = (u32)us; epoch.us_hi = (u32)(us >> 32);
        epoch_fraction = fraction;
    }
    irq_restore(flags);
    *lo = (u32)us; *hi = (u32)(us >> 32);
    return 0;
}

static int endpoint(struct endpoint *p)
{
    u32 lo, hi;
    unsigned int flags = irq_save();
    arch_cpu_serialize();
    p->tsc = rdtsc();
    int rc = pc98_pit_read_us(&lo, &hi);
    arch_cpu_serialize();
    unsigned long long end = rdtsc();
    irq_restore(flags);
    if (rc) { reject(REJECT_READ); return 0; }
    if (end < p->tsc) { reject(REJECT_ORDER); return 0; }
    p->pit = join(lo, hi); p->cost = end - p->tsc;
    return 1;
}
static unsigned long long scaled(unsigned long long cycles, u32 m, u32 s)
{ u32 remainder; return tsc_scale(cycles, m, s, 0, &remainder); }

/* Cross multiplication retains the actual rational PIT period. */
static int missing_window(unsigned long long delta, u32 us)
{
    const struct pit_setup *ps = pit_get_setup();
    unsigned long long period = (unsigned long long)ps->reload * 1000000u;
    unsigned long long deviation = delta * ps->clk_hz;
    unsigned long long k = (deviation + period / 2) / period;
    unsigned long long limit = (2u * TSC_ENDPOINT_US + (550ULL * us + 999999u) / 1000000u) * ps->clk_hz;
    unsigned long long distance = deviation > k * period ? deviation - k * period : k * period - deviation;
    return k >= 1 && k <= 2 && distance <= limit;
}
static int valid_cost(const struct window *w, u32 m, u32 s)
{
    /* Compare cycles directly: truncation must not admit endpoints over the limit. */
    unsigned long long allowance = ((unsigned long long)TSC_ENDPOINT_US << s) / m;
    return w->cost <= allowance;
}
static int calibrate(void)
{
    u32 m, s;
    unsigned int order[TSC_WINDOWS];
    for (u32 i = 0; i < collected; ++i) order[i] = i;
    for (u32 i = 1; i < collected; ++i)
        for (u32 j = i; j && windows[order[j]].cycles * windows[order[j-1]].us <
                                windows[order[j-1]].cycles * windows[order[j]].us; --j) {
            u32 t = order[j]; order[j] = order[j-1]; order[j-1] = t;
        }
    struct window *min = &windows[order[0]];
    if (!tsc_coefficient(min->cycles, min->us, &m, &s)) return 0;
    u32 keep = 0;
    for (u32 i = 0; i < collected; ++i) {
        unsigned long long t = scaled(windows[i].cycles, m, s);
        if (!valid_cost(&windows[i], m, s)) { reject(REJECT_COST); continue; }
        if (t > windows[i].us && missing_window(t - windows[i].us, windows[i].us)) {
            reject(REJECT_MISSING); continue;
        }
        windows[keep++] = windows[i];
    }
    if (keep != collected) { collected = keep; return 0; }
    struct window *max = &windows[order[collected-1]];
    unsigned long long low = min->cycles * max->us;
    unsigned long long high = max->cycles * min->us;
    if (high - low > low / 2000u) { reject(REJECT_SPREAD); return 0; }
    struct window *median = &windows[order[collected/2]];
    if (!tsc_coefficient(median->cycles, median->us, &m, &s)) return 0;
    for (u32 i = 0; i < collected; ++i) {
        unsigned long long t = scaled(windows[i].cycles, m, s);
        if (!valid_cost(&windows[i], m, s)) return 0;
        if (t > windows[i].us && missing_window(t - windows[i].us, windows[i].us)) return 0;
    }
    unsigned int flags = irq_save();
    epoch = (struct tsc_epoch){(u32)start.tsc, (u32)(start.tsc >> 32),
                               (u32)start.pit, (u32)(start.pit >> 32), m, s};
    epoch_fraction = 0; last_us = start.pit;
    ++tsc_generation; /* IO_TSC_READY_GENERATION */
    state = TSC_READY;
    irq_restore(flags);
    next_monitor = start.pit + TSC_MONITOR_US;
    have_start = 0;
    return 1;
}
static void monitor(const struct window *w)
{
    unsigned long long t = scaled(w->cycles, epoch.mult, epoch.shift);
    if (!valid_cost(w, epoch.mult, epoch.shift)) { reject(REJECT_COST); return; }
    unsigned long long d = t > w->us ? t - w->us : w->us - t;
    if (t > w->us && missing_window(d, w->us)) {
        /* N3: a second adjacent suspect counts both windows as abnormal. */
        if (++diag.missing == 1) { reject(REJECT_MISSING); return; }
        diag.abnormal = 2;
    } else {
        diag.missing = 0;
        if (d * 1000u > w->us) ++diag.abnormal;
        else diag.abnormal = 0;
    }
    consecutive_rejects = 0;
    if (diag.abnormal >= 2) {
        diag.degraded = 1; ++tsc_generation; state = TSC_FAILED;
    }
}
static void pc98_tsc_calibrate_work(u32 ms, u32 *deadline)
{
    struct endpoint end;
    if (state != TSC_CALIBRATING && state != TSC_READY) return;
    if (!work_started) { boot_ms = ms; work_started = 1; }
    if (state == TSC_CALIBRATING && ms - boot_ms >= TSC_BOOT_LIMIT_US / 1000u) {
        reject(REJECT_LIMIT); state = TSC_OFF; return;
    }
    *deadline = ms + TSC_WINDOW_US / 1000u;
    if (!endpoint(&end)) { have_start = 0; return; }
    if (!boot_start) boot_start = end.pit;
    if (state == TSC_CALIBRATING && end.pit - boot_start >= TSC_BOOT_LIMIT_US) {
        reject(REJECT_LIMIT); state = TSC_OFF; return;
    }
    if (!have_start) {
        if (state == TSC_READY && end.pit < next_monitor) return;
        start = end; have_start = 1; return;
    }
    if (end.tsc <= start.tsc) {
        reject(REJECT_ORDER); have_start = 0;
        if (state == TSC_READY) { ++tsc_generation; state = TSC_FAILED; }
        return;
    }
    if (end.pit < start.pit) { reject(REJECT_ORDER); have_start = 0; return; }
    unsigned long long elapsed = end.pit - start.pit;
    if (elapsed < TSC_WINDOW_MIN_US || elapsed > TSC_WINDOW_MAX_US) {
        if (state == TSC_READY && elapsed > TSC_WINDOW_MAX_US) {
            ++diag.late;
            diag.last_late_us = (u32)elapsed;
        } else reject(REJECT_LENGTH);
        start = end; return;
    }
    struct window w = {end.tsc - start.tsc,
                       end.cost > start.cost ? end.cost : start.cost, (u32)elapsed};
    start = end;
    if (state == TSC_READY) {
        monitor(&w); have_start = 0;
        next_monitor = end.pit + TSC_MONITOR_US - elapsed;
        *deadline = ms + (TSC_MONITOR_US - (u32)elapsed) / 1000u;
        return;
    }
    ++attempts;
    windows[collected++] = w;
    if (collected == TSC_WINDOWS && calibrate()) { *deadline = ms + 1000u; return; }
    if (collected == TSC_WINDOWS) collected = 0;
    if (attempts >= TSC_ATTEMPTS) { reject(REJECT_LIMIT); state = TSC_OFF; }
}
/* Called on the logical jiffy with IF clear. Consume the deadline before
 * requesting work so even an interrupted dispatcher cannot queue it twice. */
void platform_timer_jiffy(void)
{
    if (deadline_armed && (int)(tick_clock_ms() - next_work_ms) >= 0) {
        deadline_armed = 0;
        io_request(IO_SVC_TSC_CALIBRATE);
    }
}

static int tsc_busy;
static int tsc_step(void *unused, struct io_slice *slice)
{
    (void)unused; (void)slice;
    if (tsc_busy || !_irq_enabled() || kctx_irq_depth) return IO_MORE;
    tsc_busy = 1;
    u32 deadline = 0;
    pc98_tsc_calibrate_work(tick_clock_ms(), &deadline);
    if (state == TSC_CALIBRATING || state == TSC_READY) {
        unsigned int flags = irq_save();
        next_work_ms = deadline;
        deadline_armed = 1;
        irq_restore(flags);
    }
    tsc_busy = 0;
    return IO_DONE;
}
static const struct io_desc tsc_desc = {
    .id = IO_SVC_TSC_CALIBRATE, .default_budget_us = 120,
    .budget_min_us = 1, .budget_max_us = 500, .max_unit_us = 120,
    .default_tier = 3, .step = tsc_step,
};
int pc98_tsc_init(void)
{
    deadline_armed = 0;
    if (state == TSC_READY) ++tsc_generation;
    state = TSC_OFF;
    collected = attempts = have_start = work_started = 0; boot_start = 0;
    diag.abnormal = diag.missing = consecutive_rejects = 0;
    if (!arch_cpu_has_tsc()) return OS32_ERR_NOSYS;
    const struct pit_setup *ps = pit_get_setup();
    /* Maximum-window L must remain below half the rational PIT period. */
    if (!ps->valid || !ps->clk_hz ||
        2ULL * TSC_MAX_L_US * ps->clk_hz >= (unsigned long long)ps->reload * 1000000u)
        return OS32_ERR_NOSYS;
    if (!registered) {
        if (io_register(&tsc_desc) != 0) {
            reject(REJECT_SLOTS); return OS32_ERR_FULL;
        }
        registered = 1;
    }
    state = TSC_CALIBRATING;
    io_request(IO_SVC_TSC_CALIBRATE);
    return 0;
}
