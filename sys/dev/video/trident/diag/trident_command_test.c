/* TRIDENT_FULL_DESIGN §9 F17: synchronous serial observations through F16's
 * production loan only. gf_command_test.c:42-57 supplies the call/rc pattern.
 * CR39 diagnostic access borrows the production byte I/O seam; this file
 * owns no second device or persistent ops pointer.
 */
#include "trident_command_test.h"
#include "sys.h"
#include "sys/kern/mm/kmalloc.h"
#include "../../../../kern/mm/pgalloc.h"
#include "../trident_module.h"
#include "../../../../../lib/serial_diag.h"
#include "../../../../platform/pc98/kdebug/generated/kdebug_import_macros.h"

/* GXcopy (X11 logical ROP); test rows fit the 640-pixel timings (wider modes are rejected). */
#define TRI_TEST_PCI_REG 0x39u
#define TRI_TEST_NO_PCI_BURST 0xF9u /* X/trident_dac.c:709-721 */
#define TRI_TEST_ROP_COPY 3u
#define TRI_TEST_HEAD 0u
#define TRI_TEST_SOURCE_Y 0u
#define TRI_TEST_DEST_Y 1u
#define TRI_TEST_ROWS 2u
#define TRI_TEST_FILL 0x35u
#define TRI_TEST_PATTERN 0x5aa59669u /* byte lanes differ, unlike solid fill */
#define TRI_TEST_STRIDE 0x01020408u
#define TRI_TEST_WHITE 0xffffffffu
#define TRI_TEST_BLACK 0xff000000u
#define TRI_TEST_THIRD 0xffff0000u
#define TRI_TEST_CURSOR_SIDE 8u /* small enough for a four-corner SW sample */
/* Foreground synchronous dispatch, no state retained from the module loan. */
static u32 result_count;
static u32 cpu_row[TRI_WIDTH];
static u32 cursor_pixels[TRI_TEST_CURSOR_SIDE * TRI_TEST_CURSOR_SIDE];

static void number(const char *key, u32 value)
{
    serial_puts_polled(key);
    serial_diag_u32(value);
}
static int emit_pci(const struct TridentDiagnosticOps *o, const char *phase, int rc,
                    bool unavailable, int pci)
{
    ++result_count;
    serial_puts_polled("TRI phase="); serial_puts_polled(phase);
    serial_puts_polled(" rc="); serial_diag_i32(rc);
    serial_puts_polled(" result=");
    serial_puts_polled(unavailable ? "unavailable" : rc ? "ng" : "ok");
    if (o && o->context) {
        const struct trident_device *d = o->context;
        number(" mode=", d->mode.selected.id);
        number(" depth=", d->mode.selected.depth);
        number(" bpp=", d->mode.selected.bpp);
        number(" pitch=", d->mode.client.pitch);
        number(" video_status=", d->video.status);
        number(" video_allocated=", d->video.allocation.allocated);
        serial_puts_polled(" video_rc="); serial_diag_i32(d->video.last_rc);
    }
    if (pci >= 0) {
        serial_puts_polled(" cr39="); serial_diag_hex((u8)pci, 2);
    }
    serial_puts_polled("\r\n");
    return rc;
}
static int emit(const struct TridentDiagnosticOps *o, const char *phase, int rc,
                bool unavailable)
{
    return emit_pci(o, phase, rc, unavailable, -1);
}
static int optional(const struct TridentDiagnosticOps *o, const char *phase,
                    int rc)
{
    return emit(o, phase, rc, rc == TRI_E_NOSYS || rc == OS32_ERR_NOSYS);
}
static void remember(int *result, int rc)
{
    if (!*result && rc && rc != TRI_E_NOSYS && rc != OS32_ERR_NOSYS)
        *result = rc;
}
static bool drawable(const struct trident_device *d)
{
    return d->active && d->screen_ready && d->mode.valid && !d->returning &&
           d->res && d->res->ready && d->res->client &&
           d->mode.generation == d->res->generation;
}
/* Check the actual CPU drawing mapping, never a write_span32 I/O substitute.
 * Bound all requested rows and every dword before using the borrowed CLIENT pointer. */
static int check_rows(const struct trident_device *d, u32 rows, bool allow_ram)
{
    if (!drawable(d)) return TRI_E_STATE;
    const struct tri_surface *s = &d->mode.client;
    const struct tri_surface *display = &d->mode.display;
    if (d->res->ram_fallback ? !allow_ram :
        (s->off != display->off || s->pitch != display->pitch)) return TRI_E_NOSYS;
    if (!s->width || s->width > TRI_WIDTH || s->height < rows ||
        (s->cpp != 1u && s->cpp != 2u && s->cpp != 4u) ||
        s->pitch < (u32)s->width * s->cpp ||
        (s->pitch % sizeof(u32)) || ((uptr)d->res->client % sizeof(u32)))
        return TRI_E_SURFACE;
    u32 row_bytes = (u32)s->width * s->cpp;
    u32 bytes = s->bytes < d->res->client_bytes ? s->bytes : d->res->client_bytes;
    if (row_bytes % sizeof(u32) || bytes < row_bytes ||
        s->pitch > (bytes - row_bytes) / (rows - 1u)) return TRI_E_SURFACE;
    return 0;
}
static int client_rows(const struct trident_device *d)
{
    return check_rows(d, TRI_TEST_ROWS, false);
}
static int read_row_pci(const struct TridentDiagnosticOps *o, const char *phase,
                        u32 y, u32 count, int pci)
{
    const struct trident_device *d = o->context;
    const struct tri_surface *s = &d->mode.client;
    const volatile u32 *p = (const volatile u32 *)(d->res->client + y * s->pitch);
    int rc = 0;
    for (u32 i = 0; i < count; ++i) {
        u32 actual = p[i];
        if (actual == cpu_row[i]) continue;
        rc = TRI_E_ACCESS;
        if (serial_gate_active()) continue;
        serial_puts_polled("TRI mismatch phase="); serial_puts_polled(phase);
        number(" x=", i * sizeof(u32) / s->cpp); number(" y=", y);
        serial_puts_polled(" expected="); serial_diag_hex(cpu_row[i], 8);
        serial_puts_polled(" actual="); serial_diag_hex(actual, 8);
        serial_puts_polled("\r\n");
    }
    return emit_pci(o, phase, rc, false, pci);
}
static int read_row(const struct TridentDiagnosticOps *o, const char *phase,
                    u32 y, u32 count)
{
    return read_row_pci(o, phase, y, count, -1);
}
/* Keep the same CLIENT, width and read path for each transfer comparison.
 * Scalar stores intentionally have no intervening reads or port delays. */
static void write_row(struct trident_device *d, u32 count, bool scalar, u32 salt)
{
    const struct tri_surface *s = &d->mode.client;
    for (u32 i = 0; i < count; ++i)
        cpu_row[i] = TRI_TEST_PATTERN ^ (i * TRI_TEST_STRIDE) ^ salt;
    if (scalar) {
        volatile u32 *p = (volatile u32 *)d->res->client;
        for (u32 i = 0; i < count; ++i) p[i] = cpu_row[i];
        return;
    }
    u32 *dst = (u32 *)(d->res->client + TRI_TEST_SOURCE_Y * s->pitch);
    const u32 *src = cpu_row;
    u32 words = count;
    /* One full visible row, contiguous 32-bit stores through drawing CLIENT.
     * No byte-store loop, readback, or I/O callback between dwords. */
    __asm__ volatile ("cld; rep movsl" : "+D"(dst), "+S"(src), "+c"(words)
                      : : "memory", "cc");
}
static int cpu32_sequence(const struct TridentDiagnosticOps *o)
{
    struct trident_device *d = o->context;
    int rc = client_rows(d);
    if (rc) return optional(o, "cpu32_precheck", rc);
    bool ge = o->fill && o->copy && o->copy_direction && o->sync &&
        !d->mode.no_accel && d->accel.initialized &&
        (d->mode.features & (TRI_CAP_FILL | TRI_CAP_COPY)) ==
        (TRI_CAP_FILL | TRI_CAP_COPY);
    const struct tri_surface *s = &d->mode.client;
    u32 count = (u32)s->width * s->cpp / sizeof(u32);
    if (ge) {
        u32 fill = TRI_TEST_FILL;
        /* Match F1 ge_replicate: one byte or halfword repeated per dword. */
        if (s->cpp == 1u) fill |= fill << 8;
        if (s->cpp <= 2u) fill |= fill << 16;
        for (u32 i = 0; i < count; ++i) cpu_row[i] = fill;
        rc = o->fill(d, s, 0, TRI_TEST_SOURCE_Y, s->width, TRI_TEST_ROWS,
                     TRI_TEST_FILL, TRI_TEST_ROP_COPY);
        emit(o, "ge_fill", rc, false);
        if (rc) return rc;
        rc = read_row(o, "ge_fill_read", TRI_TEST_SOURCE_Y, count);
        if (rc) return rc;
        /* Exercise DST_ENABLE as well. Review #1: ClearSync at copy's exit only
         * polls; Sync MUST restore OPERMODE before the following CPU drawing. */
        rc = o->copy_direction(d, 1, 1);
        emit(o, "transparent_direction", rc, false);
        if (rc) return rc;
        rc = o->copy(d, s, s, 0, TRI_TEST_SOURCE_Y, 0, TRI_TEST_DEST_Y,
                     s->width, 1, TRI_TEST_ROP_COPY, true, TRI_TEST_FILL);
        emit(o, "transparent_copy", rc, false);
        if (rc) return rc;
        rc = o->sync(d);
        emit(o, "cpu32_sync", rc, false);
        if (rc) return rc;
    }
    write_row(d, count, false, 0);
    rc = read_row(o, "cpu32_read", TRI_TEST_SOURCE_Y, count);
    if (rc) return rc;
    if (!ge) return optional(o, "ge", TRI_E_NOSYS);
    rc = o->copy_direction(d, 1, 1);
    emit(o, "ge_copy_direction", rc, false);
    if (rc) return rc;
    rc = o->copy(d, s, s, 0, TRI_TEST_SOURCE_Y, 0, TRI_TEST_DEST_Y,
                 s->width, 1, TRI_TEST_ROP_COPY, false, 0);
    emit(o, "ge_copy", rc, false);
    if (rc) return rc;
    return read_row(o, "ge_copy_read", TRI_TEST_DEST_Y, count);
}
/* tri cpu32/modes: run independent comparisons even if a CPU read mismatches.
 * "no_ge" means no GE command issued by this comparison group yet; the GUI
 * and a preceding group may have used GE earlier. This is not an engine reset or a claim of power-on state.
 * A:226-277 is unchanged in production. Extra Sync is diagnostic only. */
static int cpu32_cases(const struct TridentDiagnosticOps *o, u8 pci)
{
    struct trident_device *d = o->context;
    int rc = client_rows(d);
    if (rc) return optional(o, "cpu32_precheck", rc);
    u32 count = (u32)d->mode.client.width * d->mode.client.cpp / sizeof(u32);
    write_row(d, count, false, TRI_TEST_STRIDE);
    int result = read_row_pci(o, "cpu32_no_ge_read", TRI_TEST_SOURCE_Y, count, pci);
    bool ge = o->fill && o->copy && o->copy_direction && o->sync &&
        !d->mode.no_accel && d->accel.initialized &&
        (d->mode.features & (TRI_CAP_FILL | TRI_CAP_COPY)) ==
        (TRI_CAP_FILL | TRI_CAP_COPY);
    if (!ge) {
        optional(o, "ge", TRI_E_NOSYS);
        return result ? result : TRI_E_NOSYS;
    }
    static const char *const phases[] = {
        "cpu32_fill_read", "cpu32_double_sync_read", "cpu32_scalar_read"
    };
    const struct tri_surface *s = &d->mode.client;
    for (u32 test = 0; test < 3u; ++test) {
        /* Each case starts with the same GE fill and verifies real VRAM.
         * fill's exit already performs the first Sync, exactly as in A. */
        u32 fill = TRI_TEST_FILL;
        if (s->cpp == 1u) fill |= fill << 8;
        if (s->cpp <= 2u) fill |= fill << 16;
        for (u32 i = 0; i < count; ++i) cpu_row[i] = fill;
        rc = o->fill(d, s, 0, TRI_TEST_SOURCE_Y, s->width, TRI_TEST_ROWS,
                     TRI_TEST_FILL, TRI_TEST_ROP_COPY);
        emit(o, "probe_ge_fill", rc, false);
        if (rc) return rc;
        rc = read_row(o, "probe_ge_fill_read", TRI_TEST_SOURCE_Y, count);
        if (rc) return rc;
        if (test == 1u) {
            rc = o->sync(d);
            emit(o, "probe_second_sync", rc, false);
            if (rc) return rc;
        }
        write_row(d, count, test == 2u, (test + 2u) * TRI_TEST_STRIDE);
        remember(&result, read_row_pci(o, phases[test], TRI_TEST_SOURCE_Y, count, pci));
    }
    /* Retain transparent-copy + Sync + rep and the subsequent GE copy test. */
    remember(&result, cpu32_sequence(o));
    return result;
}
/* D:539-541/581-583: bit0 controls MMIO. X/trident_dac.c:709-721:
 * NoPciBurst clears bits1/2 together, preserving bit0 and every upper bit.
 * The reference does not identify separate read/write burst bits.
 * Use the loan's byte callbacks: module-local indexed helpers cannot be linked
 * into kdebug. Always restore, including a failed disable or comparison. */
static int cpu32_pci_write(struct trident_device *d, u8 value)
{
    int rc = d->io->write8(d->io_opaque, TRI_SPACE_REGS,
                           d->cur_vga_base, TRI_TEST_PCI_REG);
    if (rc) return rc;
    return d->io->write8(d->io_opaque, TRI_SPACE_REGS,
                          d->cur_vga_base + 1u, value);
}
static int cpu32(const struct TridentDiagnosticOps *o)
{
    struct trident_device *d = o->context;
    int rc = client_rows(d);
    if (rc) return optional(o, "cpu32_precheck", rc);
    if (!d->io || !d->io->write8 || !d->io->read8)
        return optional(o, "cpu32_pci_io", TRI_E_NOSYS);
    rc = d->io->write8(d->io_opaque, TRI_SPACE_REGS,
                       d->cur_vga_base, TRI_TEST_PCI_REG);
    u8 saved = 0;
    if (!rc) rc = d->io->read8(d->io_opaque, TRI_SPACE_REGS,
                              d->cur_vga_base + 1u, &saved);
    if (rc) return emit(o, "cpu32_pci_save", rc, false);
    emit_pci(o, "cpu32_pci_original", 0, false, saved);
    int original = cpu32_cases(o, saved);
    int result = 0;
    remember(&result, original);
    u8 disabled = saved & TRI_TEST_NO_PCI_BURST;
    rc = cpu32_pci_write(d, disabled);
    emit_pci(o, "cpu32_pci_no_burst", rc, false, disabled);
    if (!rc) remember(&result, cpu32_cases(o, disabled));
    else remember(&result, rc);
    rc = cpu32_pci_write(d, saved);
    emit_pci(o, "cpu32_pci_restore", rc, false, saved);
    remember(&result, rc);
    return result ? result : original;
}
/* Compare the current image without yielding or modifying CLIENT. Only the
 * present itself is timed; serial output and VRAM verification are outside. */
#define TRI_PRESENT_RUNS 8u
static int ram_compare(const struct TridentDiagnosticOps *o)
{
    const struct trident_device *d = o->context;
    u32 bytes = d->mode.client.bytes;
    static const char *const names[] = {"rep_stosd", "rep_movsd", "dword", "byte"};
    int setup = !bytes || bytes > d->res->client_bytes ? TRI_E_SURFACE : 0;
    /* The kernel heap (192KiB) cannot hold a 300KiB frame: borrow pages
     * like sys/dev/video/geforce/diag/gf_prim_bench.c and return them after the four methods. */
    u32 pages = (bytes + PAGE_SIZE - 1u) / PAGE_SIZE;
    u32 phys = setup ? 0 : pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, (int)pages);
    u8 *buffer = phys ? (u8 *)P2V(phys) : 0;
    if (!setup && !buffer) setup = TRI_E_RESOURCE;
    int result = setup;
    for (u32 method = 0; method < 4u; ++method) {
        u32 minimum = (u32)-1, maximum = 0, count = 0;
        unsigned long long total = 0;
        int rc = setup;
        for (u32 run = 0; !rc && run < TRI_PRESENT_RUNS; ++run) {
            u32 before, after, hi;
            rc = sys_time_now(&before, &hi);
            if (rc) break;
            u32 words = bytes / sizeof(u32);
            if (method == 0) {
                u32 *dst = (u32 *)buffer, n = words;
                __asm__ volatile ("cld; rep stosl" : "+D"(dst), "+c"(n)
                                  : "a"(TRI_TEST_PATTERN) : "memory", "cc");
                for (u32 i = words * 4u; i < bytes; ++i) buffer[i] = (u8)TRI_TEST_PATTERN;
            } else if (method == 1) {
                u32 *dst = (u32 *)buffer, n = words;
                const u32 *src = (const u32 *)d->res->client;
                __asm__ volatile ("cld; rep " "movsl" : "+D"(dst), "+S"(src), "+c"(n)
                                  : : "memory", "cc");
                for (u32 i = words * 4u; i < bytes; ++i) buffer[i] = d->res->client[i];
            } else if (method == 2) {
                volatile u32 *dst = (volatile u32 *)buffer;
                for (u32 i = 0; i < words; ++i) dst[i] = TRI_TEST_PATTERN;
                for (u32 i = words * 4u; i < bytes; ++i) buffer[i] = (u8)TRI_TEST_PATTERN;
            } else {
                volatile u8 *dst = buffer;
                for (u32 i = 0; i < bytes; ++i) dst[i] = (u8)TRI_TEST_PATTERN;
            }
            rc = sys_time_now(&after, &hi);
            if (rc) break;
            u32 elapsed = after - before;
            if (elapsed < minimum) minimum = elapsed;
            if (elapsed > maximum) maximum = elapsed;
            total += elapsed;
            ++count;
        }
        ++result_count;
        serial_puts_polled("TRI phase=ram method="); serial_puts_polled(names[method]);
        number(" count=", count);
        number(" min_us=", count ? minimum : 0);
        number(" max_us=", maximum);
        number(" avg_us=", count == TRI_PRESENT_RUNS ? (u32)(total >> 3) : 0);
        serial_puts_polled(" rc="); serial_diag_i32(rc);
        serial_puts_polled("\r\n");
        remember(&result, rc);
    }
    /* pgalloc_free_n_owner returns 1 on success (sys/kern/mm/pgalloc_owner.inc). */
    if (phys && !pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, phys / PAGE_SIZE, (int)pages))
        remember(&result, TRI_E_RESOURCE);
    return result;
}
static int present_compare(const struct TridentDiagnosticOps *o)
{
    struct trident_device *d = o->context;
    if (!d->res->ram_fallback || !o->present || !o->set_present ||
        !o->clear_present || !d->io || !d->io->read8)
        return optional(o, "present_precheck", TRI_E_NOSYS);
    enum tri_present_method saved = d->present_method;
    u32 saved_ns = d->write_gap_ns, saved_loops = d->write_gap_loops;
    static const char *const names[] = {"byte", "dword_sync", "dword_wait", "dword_gap"};
    int result = 0;
    for (u32 method = TRI_PRESENT_BYTE; method <= TRI_PRESENT_DWORD_GAP; ++method) {
        const struct tri_surface *c = &d->mode.client, *v = &d->mode.display;
        u32 minimum = (u32)-1, maximum = 0, count = 0, mismatches = 0;
        unsigned long long total = 0;
        int rc = o->set_present(d, method, saved_ns);
        for (u32 run = 0; !rc && run < TRI_PRESENT_RUNS; ++run) {
            u32 before, after, hi;
            rc = sys_time_now(&before, &hi);
            if (rc) break;
            rc = o->present(d, 0, 0, c->width, c->height);
            if (rc) break;
            rc = sys_time_now(&after, &hi);
            if (rc) break;
            u32 elapsed = after - before;
            if (elapsed < minimum) minimum = elapsed;
            if (elapsed > maximum) maximum = elapsed;
            total += elapsed;
            ++count;
        }
        if (!rc) {
            for (u32 row = 0; !rc && row < c->height; ++row) {
                for (u32 i = 0; i < (u32)c->width * c->cpp; ++i) {
                    u8 actual;
                    rc = d->io->read8(d->io_opaque, TRI_SPACE_LFB,
                                      v->off + row * v->pitch + i, &actual);
                    if (rc) break;
                    if (actual != d->res->client[row * c->pitch + i]) ++mismatches;
                }
            }
        }
        if (!rc && mismatches) rc = TRI_E_ACCESS;
        ++result_count;
        serial_puts_polled("TRI phase=present");
        number(" mode=", d->mode.selected.id);
        serial_puts_polled(" method=");
        serial_puts_polled(names[method]);
        number(" count=", count);
        number(" min_us=", count ? minimum : 0);
        number(" max_us=", maximum);
        number(" avg_us=", count == TRI_PRESENT_RUNS ? (u32)(total >> 3) : 0);
        number(" mismatches=", mismatches);
        serial_puts_polled(" rc="); serial_diag_i32(rc);
        serial_puts_polled("\r\n");
        remember(&result, rc);
    }
    o->clear_present(d);
    d->present_method = saved;
    d->write_gap_ns = saved_ns; d->write_gap_loops = saved_loops;
    remember(&result, ram_compare(o));
    return result;
}
/* Alternate the image so lost writes cannot match already-correct VRAM.
 * Only visible CLIENT bytes change; eight inversions preserve the image. */
static void gap_invert(struct trident_device *d)
{
    const struct tri_surface *c = &d->mode.client;
    for (u32 y = 0; y < c->height; ++y)
        for (u32 x = 0; x < (u32)c->width * c->cpp; ++x)
            d->res->client[y * c->pitch + x] ^= 0xffu;
}
/* Each interval verifies all eight frames, outside the timed writes. */
static int gap_command(const struct TridentDiagnosticOps *o, const struct tri_request *q)
{
    struct trident_device *d = o->context;
    if (q->test == TRI_TEST_GAP || q->test == TRI_TEST_GAP_SET) {
        if (q->test == TRI_TEST_GAP_SET) {
            if (!o->set_present || !o->clear_present) return optional(o, "gap", TRI_E_NOSYS);
            int rc = o->set_present(d, TRI_PRESENT_DWORD_GAP, q->arg);
            if (rc) return optional(o, "gap", rc);
        }
        ++result_count;
        number("TRI phase=gap gap_ns=", d->write_gap_ns);
        number(" loops=", d->write_gap_loops);
        serial_puts_polled(" rc=0\r\n");
        if (q->test == TRI_TEST_GAP_SET) o->clear_present(d);
        return TRI_OK;
    }
    if (!o->set_present || !o->clear_present || !o->present || !d->res->ram_fallback ||
        !d->io || !d->io->read8) return optional(o, "gap_precheck", TRI_E_NOSYS);
    u32 saved_ns = d->write_gap_ns, saved_loops = d->write_gap_loops;
    enum tri_present_method saved_method = d->present_method;
    int result = 0;
    for (u32 ns = q->arg;;) {
        int rc = o->set_present(d, TRI_PRESENT_DWORD_GAP, ns);
        const struct tri_surface *c = &d->mode.client, *v = &d->mode.display;
        u32 minimum = (u32)-1, maximum = 0, count = 0, bad = 0;
        unsigned long long total = 0;
        bool inverted = false;
        for (u32 frame = 0; !rc && frame < TRI_PRESENT_RUNS; ++frame) {
            gap_invert(d);
            inverted = !inverted;
            u32 before, after, hi;
            rc = sys_time_now(&before, &hi);
            if (rc) break;
            rc = o->present(d, 0, 0, c->width, c->height);
            if (rc) break;
            rc = sys_time_now(&after, &hi);
            if (rc) break;
            u32 elapsed = after - before;
            if (elapsed < minimum) minimum = elapsed;
            if (elapsed > maximum) maximum = elapsed;
            total += elapsed;
            ++count;
            for (u32 row = 0; !rc && row < c->height; ++row) {
                for (u32 i = 0; i < (u32)c->width * c->cpp; ++i) {
                    u8 actual;
                    rc = d->io->read8(d->io_opaque, TRI_SPACE_LFB,
                                      v->off + row * v->pitch + i, &actual);
                    if (rc) break;
                    if (actual != d->res->client[row * c->pitch + i]) ++bad;
                }
            }
            if (rc) break;
        }
        if (inverted) gap_invert(d); /* Also restore CLIENT after an early error. */
        if (!rc && bad) rc = TRI_E_ACCESS;
        ++result_count;
        number("TRI phase=gap gap_ns=", d->write_gap_ns);
        number(" loops=", d->write_gap_loops);
        number(" count=", count);
        number(" min_us=", count ? minimum : 0);
        number(" max_us=", maximum);
        number(" avg_us=", count == TRI_PRESENT_RUNS ? (u32)(total >> 3) : 0);
        number(" mismatches=", bad);
        serial_puts_polled(" rc="); serial_diag_i32(rc);
        serial_puts_polled("\r\n");
        remember(&result, rc);
        if (q->end_ns - ns < q->step_ns) break;
        ns += q->step_ns;
    }
    o->clear_present(d);
    d->write_gap_ns = saved_ns; d->write_gap_loops = saved_loops;
    d->present_method = saved_method;
    return result;
}
static int dpms(const struct TridentDiagnosticOps *o)
{
    if (!o->dpms) return optional(o, "dpms", TRI_E_NOSYS);
    int result = 0;
    for (u32 state = TRI_DPMS_STANDBY; state <= TRI_DPMS_OFF; ++state) {
        number("TRI dpms_state=", state); serial_puts_polled("\r\n");
        int rc = o->dpms(TRI_TEST_HEAD, state);
        optional(o, "dpms_low_power", rc); remember(&result, rc);
        /* Always attempt On, including when entry to low power failed. */
        rc = o->dpms(TRI_TEST_HEAD, TRI_DPMS_ON);
        optional(o, "dpms_on", rc); remember(&result, rc);
        if (rc) break;
    }
    return result;
}
static int cursor(const struct TridentDiagnosticOps *o)
{
    struct trident_device *d = o->context;
    if (!o->cursor_image || !o->cursor_move || !o->cursor_show ||
        !(d->mode.features & TRI_CAP_CURSOR) || !d->cursor.available)
        return optional(o, "cursor", TRI_E_NOSYS);
    struct GfxCursorImage im = {.argb_pm = cursor_pixels,
        .bytes = sizeof(cursor_pixels),
        .pitch = TRI_TEST_CURSOR_SIDE * sizeof(u32),
        .width = TRI_TEST_CURSOR_SIDE, .height = TRI_TEST_CURSOR_SIDE};
    for (u32 y = 0; y < im.height; ++y)
        for (u32 x = 0; x < im.width; ++x)
            cursor_pixels[y * im.width + x] = x == y ? 0 :
                x < im.width / 2u ? TRI_TEST_BLACK : TRI_TEST_WHITE;
    int rc = o->cursor_image(TRI_TEST_HEAD, &im);
    optional(o, "cursor_two_color_transparent", rc);
    if (rc == TRI_E_NOSYS || rc == OS32_ERR_NOSYS) return rc;
    int result = 0; remember(&result, rc);
    if (!rc) {
        rc = o->cursor_show(TRI_TEST_HEAD, 1);
        optional(o, "cursor_show", rc); remember(&result, rc);
        for (u32 corner = 0; !rc && corner < 4u; ++corner) {
            i32 x = corner & 1u ? (i32)d->mode.client.width - 1 : 0;
            i32 y = corner & 2u ? (i32)d->mode.client.height - 1 : 0;
            number("TRI cursor_corner=", corner); serial_puts_polled("\r\n");
            rc = o->cursor_move(TRI_TEST_HEAD, x, y);
            optional(o, "cursor_move", rc); remember(&result, rc);
        }
    }
    int hidden = o->cursor_show(TRI_TEST_HEAD, 0);
    optional(o, "cursor_hide", hidden); remember(&result, hidden);
    /* An opaque third color must request SW fallback. The public SW cursor
     * renderer belongs to H; observe its prerequisite here without claiming
     * that an unconnected public renderer ran. */
    cursor_pixels[0] = TRI_TEST_THIRD;
    rc = o->cursor_image(TRI_TEST_HEAD, &im);
    optional(o, "cursor_sw_request", rc);
    int fallback = rc == OS32_ERR_NOSYS ? 0 : rc ? rc : TRI_E_STATE;
    emit(o, "cursor_sw_fallback", fallback, false);
    remember(&result, fallback);
    return result;
}
static int poll_video(const struct TridentDiagnosticOps *o)
{
    if (!o->poll) return optional(o, "video_poll", TRI_E_NOSYS);
    int rc = o->poll(o->context); /* F4 reads a fresh clock for this call. */
    return optional(o, "video_poll", rc);
}
static int mode(const struct TridentDiagnosticOps *o, u32 id)
{
    if (!o->set_mode) return optional(o, "mode", TRI_E_NOSYS);
    number("TRI requested_mode=", id); serial_puts_polled("\r\n");
    return optional(o, "mode", o->set_mode(id));
}
static int modes(const struct TridentDiagnosticOps *o)
{
    if (!o->set_mode) return optional(o, "modes", TRI_E_NOSYS);
    /* F10 exposes INDEX8, RGB565, XRGB8888. RGB555/packed24 await H.
     * F3's IDs are 1 + timing * TRI_FORMAT_COUNT + format, not table indices.
     * F10 may filter candidates by capacity: retain their rejection rc. */
    static const u8 formats[] = {TRI_FMT_INDEX8, TRI_FMT_RGB565, TRI_FMT_XRGB8888};
    u32 saved = o->context->mode.selected.id;
    int result = 0;
    for (u32 timing = 0; timing < TRI_TIMING_COUNT; ++timing) {
        for (u32 f = 0; f < sizeof(formats) / sizeof(formats[0]); ++f) {
            int rc = mode(o, 1u + timing * TRI_FORMAT_COUNT + formats[f]);
            if (rc == OS32_ERR_INVAL || rc == OS32_ERR_NOSYS) continue;
            remember(&result, rc);
            if (rc) goto restore;
            /* cpu32 の行の置き場は 640 幅まで。 */
            if (o->context->mode.client.width <= TRI_WIDTH) remember(&result, cpu32(o));
            remember(&result, cursor(o));
        }
    }
restore:
    remember(&result, mode(o, saved));
    return result;
}
static const struct TridentDiagnosticOps *checked_ops(void)
{
    const struct TridentDiagnosticOps *o = trident_diagnostic_ops();
    if (!o || o->version != TRIDENT_DIAGNOSTIC_OPS_VERSION ||
        o->size != TRIDENT_DIAGNOSTIC_OPS_SIZE || !o->context) return NULL;
    return o;
}

/* One synchronous CUI loan. P2..P5 may see a different aperture. */
enum { PROBE_MODES = 3 };
static u16 baseline[2][PROBE_CELLS];
static struct probe_row {
    u16 phase, mode, chars, even, attrs, first, value;
} samples[16 + 4 * PROBE_MODES];
static struct probe_mapping {
    u32 mode, client, bar0, pitch, cpp;
} mappings[PROBE_MODES];
static u32 sample_count, mapping_count, probe_mode;

static void probe(u32 phase)
{
    if (sample_count >= sizeof(samples) / sizeof(samples[0])) return;
    struct probe_row *r = &samples[sample_count++];
    *r = (struct probe_row){.phase = phase, .mode = probe_mode};
    for (unsigned plane = 0; plane < 2; ++plane) {
        const volatile u16 *v = trident_cui_plane(plane);
        for (unsigned i = 0; i < PROBE_CELLS; ++i) {
            u16 value = v[i];
            if (!phase) baseline[plane][i] = value;
            else if (baseline[plane][i] != value) {
                if (!r->chars && !r->attrs) {
                    r->first = i;
                    r->value = value;
                }
                if (plane) ++r->attrs;
                else {
                    ++r->chars;
                    if (!(i & 1)) ++r->even;
                }
            }
        }
    }
}

static void probe_report(void)
{
    for (unsigned i = 0; i < mapping_count; ++i) {
        const struct probe_mapping *m = &mappings[i];
        kprintf(ATTR_WHITE, "tri: mode=%u client=%08X BAR0=%08X pitch=%u cpp=%u\n",
                m->mode, m->client, m->bar0, m->pitch, m->cpp);
    }
    for (unsigned i = 0; i < sample_count; ++i) {
        const struct probe_row *r = &samples[i];
        kprintf(ATTR_WHITE, "tri: probe=P%u mode=%u chars=%u even=%u odd=%u attrs=%u first=",
                r->phase, r->mode, r->chars, r->even, r->chars - r->even, r->attrs);
        if (r->chars || r->attrs)
            kprintf(ATTR_WHITE, "%u:%04X\n", r->first, r->value);
        else
            kprintf(ATTR_WHITE, "-\n");
    }
}

static int cui_draw(const struct TridentDiagnosticOps *o, u32 id)
{
    static const u8 index[] = {15, 14, 13, 12, 11, 10, 9, 0};
    static const u16 rgb565[] = {0xffff, 0xffe0, 0x07ff, 0x07e0,
                                 0xf81f, 0xf800, 0x001f, 0};
    static const u32 rgb[] = {0xffffff, 0xffff00, 0x00ffff, 0x00ff00,
                              0xff00ff, 0xff0000, 0x0000ff, 0};
    struct trident_device *d = o->context;
    const struct tri_surface *s = &d->mode.client;
    const struct tri_mode *m = &d->mode.selected;
    u32 cpp = 1u << (id / 2u);
    int rc = check_rows(d, TRI_HEIGHT, true);
    if (rc) return rc;
    if (m->id != id || m->hd != TRI_WIDTH || m->vd != TRI_HEIGHT ||
        m->bpp != cpp * 8u || m->depth != (cpp == 4 ? 24u : cpp * 8u) ||
        s->width != TRI_WIDTH || s->height != TRI_HEIGHT || s->cpp != cpp ||
        !o->sync || (d->res->ram_fallback && !o->present)) return TRI_E_STATE;
    rc = o->sync(d);
    if (rc) return rc;

    const struct trident_resources *res = d->res;
    mappings[mapping_count++] = (struct probe_mapping){
        id, res->ram_fallback ? V2P(res->client) : res->bar0_phys + s->off,
        res->bar0_phys, s->pitch, cpp
    };
    for (u32 y = 0; y < TRI_HEIGHT; ++y) {
        volatile u8 *row = d->res->client + y * s->pitch;
        for (u32 x = 0; x < TRI_WIDTH; ++x) {
            u32 color = x / 80u;
            if (x < 4 || x >= 636 || y < 4 || y >= 476) color = 0;
            else if (y >= 432) {
                /* Center each 32px marker in a 48px cell. */
                bool marker = y >= 440 && y < 472 && x / 48u <= id / 2u &&
                              x % 48u >= 8 && x % 48u < 40;
                color = marker ? 0 : 7;
            }
            if (cpp == 1) row[x] = index[color];
            else if (cpp == 2) ((volatile u16 *)row)[x] = rgb565[color];
            else ((volatile u32 *)row)[x] = rgb[color];
        }
    }
    probe(3);
    if (d->res->ram_fallback)
        rc = o->present(d, 0, 0, TRI_WIDTH, TRI_HEIGHT);
    probe(4);
    return rc;
}

static int cui_show(const struct TridentDiagnosticOps *o,
                    const struct tri_request *q, bool *aborted)
{
    bool single = q->test == TRI_TEST_MODE;
    for (u32 id = single ? q->arg : 1; id <= 5; id += 2) {
        if (exec_hwb_abort_take()) goto abort;
        probe_mode = id;
        int rc = mode(o, id);
        if (exec_hwb_abort_take()) {
            *aborted = true;
            return rc ? rc : OS32_ERR_IO;
        }
        if (rc) return rc;
        rc = cui_draw(o, id);
        optional(o, "draw", rc);
        if (rc) return rc;
        if (id == 1) serial_puts_polled("TRI index=15,14,13,12,11,10,9,0\r\n");

        u32 lo, hi, start;
        rc = sys_time_now(&lo, &hi);
        emit(o, "visible", rc, false);
        if (rc) return rc;
        number("TRI visible_us_hi=", hi);
        number(" visible_us_lo=", lo);
        serial_puts_polled("\r\n");
        rc = sys_time_now(&start, &hi);
        while (!rc) {
            if (exec_hwb_abort_take()) goto abort;
            rc = sys_time_now(&lo, &hi);
            if (!rc && lo - start >= (single ? 10000000u : 5000000u)) break;
        }
        emit(o, "hold_done", rc, false);
        if (rc || single) return rc;
    }
    return 0;
abort:
    *aborted = true;
    return OS32_ERR_IO;
}

static int cui_modes(const struct tri_request *q, struct trident_device *device)
{
    if (q->test == TRI_TEST_MODE &&
        q->arg != 1u + TRI_FMT_INDEX8 && q->arg != 1u + TRI_FMT_RGB565 &&
        q->arg != 1u + TRI_FMT_XRGB8888) return TRI_E_INVAL;
    if (gfx_is_started()) return OS32_ERR_BUSY;

    (void)exec_hwb_abort_take(); /* Discard STOP left at the prompt. */
    int x = console_get_cursor_x(), y = console_get_cursor_y();
    sample_count = mapping_count = 0;
    probe_mode = TRI_MODE_DEFAULT_ID;
    device->route_probe = probe;
    /* P0 is only the comparison baseline. The route owns text restoration. */
    probe(0);
    trident_cui_stop();
    gfx_init();
    bool started = gfx_is_started();
    bool aborted = exec_hwb_abort_take();
    const struct TridentDiagnosticOps *o = checked_ops();
    int rc = aborted ? OS32_ERR_IO : TRI_E_STATE;
    if (!aborted && started && o && drawable(o->context))
        rc = cui_show(o, q, &aborted);

    if (started) gfx_shutdown();
    int drain = input_display_restore_drain();
    aborted |= exec_hwb_abort_take();
    device->route_probe = NULL;
    trident_cui_restore(x, y);
    probe(7);
    probe_report();
    int restore = gfx_is_started() || drain < 0 ? OS32_ERR_IO : 0;
    if (aborted) emit(NULL, "abort", OS32_ERR_IO, false);
    emit(NULL, "return98", restore, false);
    if (!rc) {
        if (aborted) rc = OS32_ERR_IO;
        else if (restore) rc = restore;
    }
    return optional(NULL, "end", rc);
}

/* Wire validation precedes borrowing the production device or changing it.
 * Like gfinit.c's gf_command_dispatch, copy a complete fixed-size request and
 * return the same rc in the reply and the call result. */
i32 trident_command_call(void *buf, u32 size)
{
    if (!buf || size != sizeof(struct tri_request)) return TRI_E_INVAL;
    struct tri_request q = *(const struct tri_request *)buf;
    result_count = 0;
    int rc;
    if (q.version != TRI_COMMAND_VERSION || q.size != sizeof(q) ||
        q.test > TRI_TEST_GE_MASK || q.rc || q.result_count ||
        (q.test != TRI_TEST_GAP_SWEEP && (q.end_ns || q.step_ns)) ||
        (q.test == TRI_TEST_GAP_SWEEP && (!q.step_ns || q.arg > q.end_ns)) ||
        (q.test != TRI_TEST_MODE && q.test != TRI_TEST_GAP_SET &&
         q.test != TRI_TEST_GAP_SWEEP && q.test != TRI_TEST_GE_MASK && q.arg) ||
        (q.test == TRI_TEST_MODE && (!q.arg || q.arg > TRI_MODE_COUNT))) {
        rc = TRI_E_INVAL;
        goto reply;
    }
    if (serial_gate_active()) {
        rc = TRI_E_BUSY;
        goto reply;
    }
    const struct TridentDiagnosticOps *o = checked_ops();
    if (!o) {
        rc = emit(NULL, "precheck", TRI_E_MODULE, true);
        goto reply;
    }
    if (q.test == TRI_TEST_GE_MASK) {
        rc = TRI_E_INVAL;
        if (!(q.arg & ~TRI_GE_ALL)) {
            if (((q.arg ^ o->context->settings.ge) & TRI_GE_BASE) && gfx_is_started()) {
                rc = OS32_ERR_BUSY;
                goto reply;
            }
            o->context->settings.ge = q.arg;
            rc = TRI_OK;
        }
        goto reply;
    }
    if ((q.test == TRI_TEST_MODE || q.test == TRI_TEST_MODES) &&
        !con_sink_is_enabled()) {
        rc = cui_modes(&q, o->context);
        goto reply;
    }
    if (!drawable(o->context)) {
        rc = emit(o, "precheck", TRI_E_STATE, true);
        goto reply;
    }
    switch (q.test) {
    case TRI_TEST_ALL:
        rc = modes(o);
        /* A failed mode change can leave the display inactive. The individual
         * adapters retain their own unavailable/error reports in that case. */
        remember(&rc, dpms(o));
        remember(&rc, poll_video(o));
        break;
    case TRI_TEST_MODES: rc = modes(o); break;
    case TRI_TEST_MODE: rc = mode(o, q.arg); break;
    case TRI_TEST_DPMS: rc = dpms(o); break;
    case TRI_TEST_CURSOR: rc = cursor(o); break;
    case TRI_TEST_CPU32: rc = cpu32(o); break;
    case TRI_TEST_POLL: rc = poll_video(o); break;
    case TRI_TEST_PRESENT: rc = present_compare(o); break;
    case TRI_TEST_GAP: case TRI_TEST_GAP_SET: case TRI_TEST_GAP_SWEEP:
        rc = gap_command(o, &q); break;
    default: rc = TRI_E_INVAL; break;
    }
    optional(o, "end", rc);
reply:
    q.rc = rc;
    q.result_count = result_count;
    *(struct tri_request *)buf = q;
    return rc;
}
