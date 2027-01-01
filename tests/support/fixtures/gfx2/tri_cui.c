#include "sys/dev/video/trident/diag/trident_command_test.c"

static struct trident_resources res;
static struct trident_device dev;
static u32 buffer[480 * 644];
static int gui, gate, missing, running, bad;
static int starts, stops, drains, restores, calls, frames, presents, phases, returns;
static u32 single, now, visible_at;
static int expected_count, expected_error, expected_rc, rc_count, negative;
static enum { IDLE, TIME_HI, TIME_LO, PHASE_NAME, RC_LABEL, RC_VALUE } field;
static int stamps, holds, prompt;

enum scenario {
    NORMAL, STALE, AFTER_INIT, SECOND_MODE, LAST_HOLD, NO_START,
    INACTIVE, STILL_RUNNING, DRAIN_ERROR, LOST_OPS, MODE_ERROR, SHORT_ROW
};
static enum scenario fault;

// These allocation paths belong to other diagnostics.
u32 pgalloc_alloc_phys(u32 owner, int n) { bad = 1; return 0; }
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n) { bad = 1; return 0; }
int serial_gate_active(void) { return gate; }
int con_sink_is_enabled(void) { return gui; }
int console_get_cursor_x(void) { return 17; }
int console_get_cursor_y(void) { return 23; }
int gfx_is_started(void) { return running; }

static u16 planes[2][2000];
static unsigned rows, maps;
volatile u16 *trident_cui_plane(unsigned attr)
{
    return planes[attr];
}

static int hidden, resumed;
static u16 original(unsigned plane, unsigned i)
{
    return 0x1000 + plane * 0x2000 + i;
}

static void text_stop(unsigned port, unsigned cmd)
{
    if (port != 0x62 || cmd != 0x0c || hidden || starts) bad = 1;
    for (unsigned p = 0; p < 2; ++p)
        for (unsigned i = 0; i < 2000; ++i)
            if (baseline[p][i] != original(p, i)) bad = 1;
    hidden++;
}

static void restore_planes(void)
{
    for (unsigned p = 0; p < 2; ++p)
        for (unsigned i = 0; i < 2000; ++i)
            planes[p][i] = original(p, i);
}

void gfx_init(void)
{
    if (hidden != 1 || resumed) bad = 1;
    starts++;
    if (!dev.route_probe) { bad = 1; return; }
    dev.route_probe(1);
    planes[0][0] = 0xffff;
    planes[0][1999] = planes[0][2] = planes[1][1999] = 1;
    dev.route_probe(2);
    running = fault != NO_START;
    if (!running) restore_planes();
    dev.active = fault != INACTIVE;
    res.client = running ? (u8 *)buffer : NULL;
}

void gfx_shutdown(void)
{
    if (!running || drains) bad = 1;
    dev.active = false;
    res.client = NULL;
    dev.route_probe(5);
    dev.route_probe(6);
    restore_planes();
    stops++;
    running = fault == STILL_RUNNING;
}

int input_display_restore_drain(void)
{
    if (stops != (fault != NO_START)) bad = 1;
    drains++;
    return fault == DRAIN_ERROR ? -1 : 0;
}

static void check_image(void)
{
    for (unsigned p = 0; p < 2; ++p)
        for (unsigned i = 0; i < 2000; ++i)
            if (planes[p][i] != original(p, i)) bad = 1;
}

static void resume_text(void)
{
    if (hidden != 1 || drains != 1 || restores) bad = 1;
    check_image();
    resumed++;
}

static void restore_cursor(int x, int y)
{
    if (resumed != 1) bad = 1;
    if (x != 17 || y != 23 || drains != 1) bad = 1;
    restores++;
}

#define outp text_stop
#define io_wait() ((void)0)
#define display_restore_98 resume_text
#define console_set_cursor restore_cursor
#include "sys/platform/pc98/kdebug/trident_cui.inc"

u32 exec_hwb_abort_take(void)
{
    if (prompt) return 0;
    prompt = (fault == STALE && !starts) ||
             (fault == AFTER_INIT && starts) ||
             (fault == SECOND_MODE && calls == 2) ||
             (fault == LAST_HOLD && frames == 3 && now - visible_at >= 1000000);
    return prompt;
}

int sys_time_now(u32 *lo, u32 *hi)
{
    if (now - 0xffff0000u > 20000000u) return OS32_ERR_IO;
    *lo = now;
    *hi = 42;
    now += 10000;
    return 0;
}

static int set_fake(u32 id)
{
    if (!running || !dev.active) return TRI_E_STATE;
    if (id != (single ? single : 1u + 2u * calls)) bad = 1;
    calls++;
    if (fault == MODE_ERROR && id == 3) return TRI_E_RESOURCE;
    int cpp = id == 1 ? 1 : id == 3 ? 2 : 4;
    int pitch = 640 * cpp + 16;
    dev.mode.selected = (struct tri_mode){
        .id = id, .hd = 640, .vd = 480, .depth = cpp == 4 ? 24 : cpp * 8,
        .bpp = cpp * 8
    };
    dev.mode.client = dev.mode.display = (struct tri_surface){
        0, pitch * 480, pitch, 640, 480, cpp
    };
    res.client = (u8 *)buffer;
    res.client_bytes = pitch * 480 - (fault == SHORT_ROW ? 17 : 0);
    for (int i = 0; i < pitch * 120; i++) buffer[i] = 0xabababab;
    return 0;
}

static int sync_fake(struct trident_device *v) { return !running || !dev.active || v != &dev; }

static int present_fake(struct trident_device *v, int x, int y, int w, int h)
{
    if (!running || !dev.active) return TRI_E_STATE;
    planes[0][1] = 1;
    presents++;
    return v != &dev || x || y || w != 640 || h != 480;
}

const struct TridentDiagnosticOps *trident_diagnostic_ops(void)
{
    static struct TridentDiagnosticOps ops = {
        .context = &dev, .version = TRIDENT_DIAGNOSTIC_OPS_VERSION,
        .size = TRIDENT_DIAGNOSTIC_OPS_SIZE, .set_mode = set_fake,
        .present = present_fake, .sync = sync_fake
    };
    return missing || (fault == LOST_OPS && running) ? 0 : &ops;
}

static void pixels(void)
{
    static const int bars[] = {7, 6, 3, 2, 5, 4, 1, 0};
    static const int palette[] = {0, 9, 12, 13, 10, 11, 14, 15};
    int id = dev.mode.selected.id, cpp = dev.mode.client.cpp;
    for (int y = 0; y < 480; y++) {
        u8 *row = res.client + y * (640 * cpp + 16);
        for (int x = 0; x < 640; x++) {
            int m = bars[x / 80];
            if (y >= 432) {
                m = 0;
                for (int k = 0; k < (id + 1) / 2; k++)
                    if (x >= 8 + 48*k && x < 40 + 48*k && y >= 440 && y < 472) m = 7;
            }
            if (x <= 3 || x > 635 || y <= 3 || y > 475) m = 7;
            int r = m & 4 ? 255 : 0, g = m & 2 ? 255 : 0, b = m & 1 ? 255 : 0;
            int v = cpp == 1 ? palette[m] : cpp == 2 ?
                (r >> 3) * 2048 + (g >> 2) * 32 + (b >> 3) : r * 65536 + g * 256 + b;
            for (int j = 0; j < cpp; j++)
                if (row[x*cpp+j] != (u8)(v >> (j*8))) bad = 1;
        }
        for (int i = 0; i < 16; i++) if (row[640*cpp+i] != 0xab) bad = 1;
    }
}

static int eq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

void __cdecl kprintf(u8 attr, const char *fmt, ...)
{
    if (restores != 1 || dev.route_probe) bad = 1;
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    if (eq(fmt, "tri: mode=%u client=%08X BAR0=%08X pitch=%u cpp=%u\n")) {
        unsigned id = single ? single : 1 + 2 * maps;
        unsigned cpp = 1u << (id / 2);
        if (__builtin_va_arg(ap, unsigned) != id ||
            __builtin_va_arg(ap, unsigned) != (res.ram_fallback ? V2P(buffer) : res.bar0_phys) ||
            __builtin_va_arg(ap, unsigned) != res.bar0_phys ||
            __builtin_va_arg(ap, unsigned) != 640 * cpp + 16 ||
            __builtin_va_arg(ap, unsigned) != cpp) bad = 1;
        maps++;
    } else if (eq(fmt, "tri: probe=P%u mode=%u chars=%u even=%u odd=%u attrs=%u first=")) {
        unsigned phase = __builtin_va_arg(ap, unsigned);
        unsigned id = __builtin_va_arg(ap, unsigned);
        unsigned changed = rows >= 2 && phase != 7;
        if (fault == NORMAL) {
            unsigned end = single ? 5 : 9;
            unsigned want = rows < 3 ? rows : rows >= end ? rows - end + 5 : 3 + (rows - 3) % 2;
            if (phase != want || id != (rows < 3 ? 1 : single ? single :
                rows >= end ? 5 : 1 + 2 * ((rows - 3) / 2))) bad = 1;
        }
        // Present changes one odd cell through subsequent mode changes.
        unsigned extra = changed && res.ram_fallback && rows >= 4;
        if (__builtin_va_arg(ap, unsigned) != 3 * changed + extra ||
            __builtin_va_arg(ap, unsigned) != 2 * changed ||
            __builtin_va_arg(ap, unsigned) != changed + extra ||
            __builtin_va_arg(ap, unsigned) != changed) bad = 1;
        rows++;
    } else if (rows <= 2 || rows == sample_count) {
        if (!eq(fmt, "-\n")) bad = 1;
    } else if (!eq(fmt, "%u:%04X\n") || __builtin_va_arg(ap, unsigned) ||
               __builtin_va_arg(ap, unsigned) != 0xffff) bad = 1;
    __builtin_va_end(ap);
}

static void check_phase(const char *name)
{
    static const char *const cycle[] = {"mode", "draw", "visible", "hold_done"};
    const char *want;
    expected_rc = 0;
    if (expected_count == 1 || phases == expected_count) {
        want = expected_count == 1 ? "precheck" : "end";
        expected_rc = expected_error;
    } else if (phases == expected_count - 1) {
        want = "return98";
        if (fault == STILL_RUNNING || fault == DRAIN_ERROR) expected_rc = OS32_ERR_IO;
    } else if (phases == expected_count - 2 &&
               (fault == AFTER_INIT || fault == SECOND_MODE || fault == LAST_HOLD)) {
        want = "abort";
        expected_rc = OS32_ERR_IO;
    } else {
        want = cycle[(phases - 1) % 4];
        if (phases == expected_count - 2 && (fault == MODE_ERROR || fault == SHORT_ROW))
            expected_rc = expected_error;
    }
    if (!eq(name, want)) bad = 1;
}

void serial_puts_polled(const char *s)
{
    if (field == PHASE_NAME) {
        check_phase(s);
        field = RC_LABEL;
    } else if (field == RC_LABEL) {
        if (!eq(s, " rc=")) bad = 1;
        negative = 0;
        field = RC_VALUE;
        return;
    } else if (field == RC_VALUE && eq(s, "-")) {
        if (negative) bad = 1;
        negative = 1;
        return;
    } else if (field) {
        u32 v = 0;
        if (!*s) bad = 1;
        for (; *s; s++) {
            if (*s < '0' || *s > '9') bad = 1;
            v = v * 10 + *s - '0';
        }
        if (field == RC_VALUE) {
            if (negative != (expected_rc < 0) || (negative ? 0u - v : v) != (u32)expected_rc)
                bad = 1;
            rc_count++;
            field = IDLE;
            return;
        }
        if (v != (field == TIME_HI ? 42 : visible_at - 10000)) bad = 1;
        if (field == TIME_LO) stamps++;
        field = IDLE;
        return;
    }
    if (eq(s, "TRI visible_us_hi=")) field = TIME_HI;
    if (eq(s, " visible_us_lo=")) field = TIME_LO;
    if (eq(s, "TRI phase=")) { phases++; field = PHASE_NAME; }
    if (eq(s, "return98")) returns++;
    if (eq(s, "visible")) {
        if (!running || !dev.active || !res.client) { bad = 1; return; }
        pixels();
        frames++;
        visible_at = now;
        if (presents != frames * res.ram_fallback) bad = 1;
    }
    if (eq(s, "hold_done")) {
        holds++;
        if (now - visible_at != (single ? 10010000 : 5010000)) bad = 1;
    }
}

static int run(int test, int arg, int error, int count, int modes, int shown)
{
    struct tri_request q = {TRI_COMMAND_VERSION, sizeof(q), test, arg};
    int enter = count >= 2;
    rows = maps = 0;
    hidden = resumed = 0;
    restore_planes();
    res.bar0_phys = 0xe0000000;
    expected_count = count;
    expected_error = error;
    rc_count = 0;
    field = IDLE;
    single = arg;
    starts = stops = drains = restores = returns = prompt = 0;
    holds = stamps = frames = calls = presents = phases = 0;
    now = 0xffff0000;
    int rc = trident_command_call(&q, sizeof(q));
    if (enter && fault == NORMAL && (rows != 6 + 2 * shown || maps != shown)) bad = 1;
    return bad || rc != error || q.rc != rc || q.result_count != count ||
           field || rc_count != count || phases != count ||
           calls != modes || frames != shown || stamps != frames ||
           holds != shown - (fault == LAST_HOLD) || starts != enter ||
           stops != (enter && fault != NO_START) || drains != enter ||
           restores != enter || returns != enter;
}

#define CHECK(x) do { if (x) return 1; } while (0)
static int test_all(void)
{
    res.ready = dev.screen_ready = dev.mode.valid = true;
    res.client = (u8 *)buffer;
    dev.res = &res;
    CHECK(run(TRI_TEST_GE_MASK, 3, 0, 0, 0, 0) || dev.settings.ge != 3);
    CHECK(run(TRI_TEST_GE_MASK, 16, 0, 0, 0, 0) || dev.settings.ge != 16);
    CHECK(run(TRI_TEST_GE_MASK, 191, 0, 0, 0, 0) || dev.settings.ge != 191);
    CHECK(run(TRI_TEST_GE_MASK, 63, 0, 0, 0, 0) || dev.settings.ge != 63);
    CHECK(run(TRI_TEST_GE_MASK, 31, 0, 0, 0, 0) || dev.settings.ge != 31);
    CHECK(run(TRI_TEST_GE_MASK, 15, 0, 0, 0, 0) || dev.settings.ge != 15);
    CHECK(run(TRI_TEST_GE_MASK, 7, 0, 0, 0, 0) || dev.settings.ge != 7);
    CHECK(run(TRI_TEST_GE_MASK, 3, 0, 0, 0, 0) || dev.settings.ge != 3);
    CHECK(run(TRI_TEST_GE_MASK, 256, TRI_E_INVAL, 0, 0, 0) || dev.settings.ge != 3);
    gui = running = 1;
    CHECK(run(TRI_TEST_GE_MASK, 2, OS32_ERR_BUSY, 0, 0, 0) || dev.settings.ge != 3);
    CHECK(run(TRI_TEST_GE_MASK, 1, 0, 0, 0, 0) || dev.settings.ge != 1);
    CHECK(run(TRI_TEST_GE_MASK, 3, 0, 0, 0, 0) || dev.settings.ge != 3);
    gui = running = 0;
    CHECK(run(TRI_TEST_GE_MASK, 0, 0, 0, 0, 0) || dev.settings.ge);
    gui = running = 1;
    CHECK(run(TRI_TEST_GE_MASK, 1, OS32_ERR_BUSY, 0, 0, 0) || dev.settings.ge);
    gui = running = 0;
    for (int i = 1; i <= 15; i++)
        if (i != 1 && i != 3 && i != 5)
            CHECK(run(TRI_TEST_MODE, i, TRI_E_INVAL, 0, 0, 0));
    gate = 1;
    CHECK(run(TRI_TEST_MODES, 0, TRI_E_BUSY, 0, 0, 0));
    gate = 0;
    missing = 1;
    CHECK(run(TRI_TEST_MODES, 0, TRI_E_MODULE, 1, 0, 0));
    missing = 0;
    gui = 1;
    CHECK(run(TRI_TEST_MODES, 0, TRI_E_STATE, 1, 0, 0));
    gui = 0;
    CHECK(run(TRI_TEST_CPU32, 0, TRI_E_STATE, 1, 0, 0));
    running = 1;
    CHECK(run(TRI_TEST_MODES, 0, OS32_ERR_BUSY, 0, 0, 0));
    running = 0;

    static const struct { enum scenario kind; int rc, count, modes, shown; } cases[] = {
        {STALE, 0, 14, 3, 3},
        {AFTER_INIT, OS32_ERR_IO, 3, 0, 0},
        {SECOND_MODE, OS32_ERR_IO, 8, 2, 1},
        {LAST_HOLD, OS32_ERR_IO, 14, 3, 3},
        {NO_START, TRI_E_STATE, 2, 0, 0},
        {INACTIVE, TRI_E_STATE, 2, 0, 0},
        {STILL_RUNNING, OS32_ERR_IO, 14, 3, 3},
        {DRAIN_ERROR, OS32_ERR_IO, 14, 3, 3},
        {LOST_OPS, TRI_E_STATE, 2, 0, 0},
        {MODE_ERROR, TRI_E_RESOURCE, 7, 2, 1},
        {SHORT_ROW, TRI_E_SURFACE, 4, 1, 0}
    };
    for (unsigned i = 0; i < sizeof(cases)/sizeof(cases[0]); i++) {
        fault = cases[i].kind;
        CHECK(run(TRI_TEST_MODES, 0, cases[i].rc, cases[i].count, cases[i].modes, cases[i].shown));
        running = 0;
    }
    fault = NORMAL;
    for (int ram = 0; ram < 2; ram++) {
        res.ram_fallback = ram;
        CHECK(run(TRI_TEST_MODES, 0, 0, 14, 3, 3));
        for (int i = 1; i <= 5; i += 2)
            CHECK(run(TRI_TEST_MODE, i, 0, 6, 1, 1));
    }
    return 0;
}

void _start(void)
{
    int rc = test_all();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
}
