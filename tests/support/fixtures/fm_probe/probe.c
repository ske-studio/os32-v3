#include "idt.h"
#define TICK_PROBE
#include "sys/dev/sound/fm/fm_module.c"
#undef TICK_PROBE
#include "opn_chip.h"
#include "no_pcm.h"
#include "sys/platform/pc98/pic.c" /* Reset boot-only latches between machine scenarios. */

extern int fm_module_init(FmModuleApi *);
static struct opn_chip *attached;
static int recording;
static unsigned selected[2], registers[2][256], keys, fifo;
void (*fm_write_failed)(void);
int (*fm_read_mixer)(void);
volatile u32 kctx_irq_depth;

static enum opn_probe_result registered;
static unsigned status, id, index_reg, feature, alt_status, alt_data;
static unsigned writes, reads, alt_reads, imr_writes, mask = 0xff, elapsed;
static unsigned busy_after_ff, busy_reads, timer_reads;
static int frozen_clock, unstable_feature;
static unsigned feature_reads, fifo_reads;
static unsigned trace[16], trace_count;
static int ticks, fail_stop, fail_restore, restores;

static void require(int ok, const char *why)
{
    if (ok) return;
    unsigned n = 0;
    while (why[n]) ++n;
    __asm__ volatile("int $0x80" :: "a"(4), "b"(2), "c"(why), "d"(n) : "memory");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(1));
    __builtin_unreachable();
}

/* Stage A bus model. SNDboard=14 and 4 share the same 86 feature ID. */
unsigned fm_if = 1;
static u8 memory[262144];
static unsigned capacity, hole, fixed, active, trials, phase, polls, cursor, transfers;
static unsigned trials_before_attach;
static unsigned ram_reg, irq_writes, ram_id;
STATIC_ASSERT(FM_MODULE_OPS_VERSION == 6 && FM_MODULE_API_SLOTS == 19, fm_api);

static unsigned ram_data(int write, unsigned value)
{
    unsigned i = trials % 9;
    unsigned address = i == 8 ? 0x3fffc : i * 32768;
    unsigned count = trials < 9 ? 1 : 3;
    require(!fm_if && !polls, "RAM BRDY");
    if (active > 1 || (!phase && write && !ram_reg && !value)) {
        unsigned end[] = {0x0000, 0x1080, 0x101c};
        require(write && active <= 3 && ((ram_reg << 8) | value) == end[active - 1],
                "RAM cleanup");
        ++active;
        return 0;
    }
    if (phase < 11) {
        unsigned setup[] = {0x0001, 0x1013, 0x1080, trials < 9 ? 0x0060 : 0x0020,
                            0x0100, 0x0200 | ((address >> 2) & 255), 0x0300 | (address >> 10),
                            0x04ff, 0x05ff, 0x0cff, 0x0dff};
        require(write && trials < 18 && ((ram_reg << 8) | value) == setup[phase],
                "RAM setup");
        if (phase == 6) cursor = address;
    } else if (phase < 11 + count * 2) {
        if (phase & 1) {
            require(write && ram_reg == 0x10 && value == 0x80, "RAM clear");
        } else {
            require(ram_reg == 8 && write == (trials < 9), "RAM direction");
            polls = 3;
            ++transfers;
            int present = capacity && cursor / 32768 != hole;
            if (write) {
                require(value == 0x35 + i, "RAM pattern");
                if (present) memory[cursor % capacity] = value;
            } else {
                value = 0xff;
                if (phase == 16 && present)
                    value = fixed ? 0x35 : memory[(cursor - 2) % capacity];
            }
            ++cursor;
        }
    } else {
        require(write && ((phase & 1) ? (!ram_reg && !value) :
                (ram_reg == 0x10 && value == 0x80)), "RAM stop");
        if (!(phase & 1)) {
            phase = 0;
            ++trials;
            return 0;
        }
    }
    ++phase;
    return value;
}

void *kmemcpy(void *dst, const void *src, u32 n)
{
    for (u32 i = 0; i < n; ++i) ((uchar *)dst)[i] = ((const uchar *)src)[i];
    return dst;
}
void kprintf(u8 attr, const char *fmt, ...) { (void)attr; (void)fmt; }
int sys_time_now(u32 *lo, u32 *hi)
{
    if (lo) *lo = elapsed;
    if (hi) *hi = 0;
    return 0;
}
void snd2_chip_fault(u32 dev) { (void)dev; }
int snd2_chip_register(const SndChipBackend *be, void *chip, const SND2_DevInfo *info)
{
    (void)be; (void)info;
    if (trials_before_attach) {
        require(trials == trials_before_attach && !active && irq_writes == 2 &&
                feature == ram_id, "RAM before attach");
        trials_before_attach = 0;
    }
    attached = chip;
    registered = attached->model;
    return 1;
}
int snd2_chip_unregister(u32 device) { (void)device; registered = OPN_PROBE_UNKNOWN; return 0; }
const u32 *module_exports(struct module_handle handle) { (void)handle; return 0; }
int res_owner_get(void) { return 0; }
int snd2_chip_implicit(int owner) { (void)owner; return 0; }

static int diag_busy, mixer_error, setting_reads, diag_closes, restore_error;
int snd2_chip_dev_info(u32 index, SND2_DevInfo *out)
{
    if (index) return OS32_ERR_INVAL;
    *out = (SND2_DevInfo){.kind = SND2_KIND_FM, .dev = 16};
    return 0;
}
int snd2_chip_caps(u32 dev, SND2_ChipCaps *out, u32 size)
{
    *out = (SND2_ChipCaps){.base_port = OPN_ADDR, .chip = SND2_CHIP_OPNA};
    return 0;
}
int snd2_chip_diag_open(u32 dev, u32 *h)
{
    if (diag_busy) return OS32_ERR_BUSY;
    *h = dev;
    return 0;
}
int snd2_chip_read(u32 h, u32 bank, u32 what, u32 reg)
{
    if (reg == SSG_REG_MIXER && mixer_error) return OS32_ERR_IO;
    if (reg == 0x0e && !mixer_error) require(index_reg == SSG_REG_MIXER, "fresh mixer selection");
    outp(OPN_ADDR, reg);
    if (reg == 0x0e) ++setting_reads;
    return id;
}
int snd2_chip_close(u32 h) { outp(OPN_ADDR, 0x10); ++diag_closes; return 0; }

int snd2_chip_diag_close(u32 h, u32 reg)
{
    snd2_chip_close(h);
    if (restore_error) return OS32_ERR_IO;
    outp(OPN_ADDR, reg);
    return 0;
}

static int sound_irq(unsigned irq, void *arg) { (void)irq; (void)arg; return IRQ_NONE; }

unsigned inp(unsigned port)
{
    if (recording) return 0;
    ++reads;
    if (port == OPNA_BANK1_ADDR) {
        require(active && fm_if && polls, "RAM BRDY");
        /* EOS throughout, then busy with BRDY, finally ready. */
        --polls;
        return polls == 2 ? 4 : polls ? 0x8c : 0x0c;
    }
    if (port == OPNA_BANK1_DATA) return ram_data(0, 0);
    if (port == OPNA_ID_PORT && feature_reads < 2)
        require(!fm_if, "legacy probe IF");
    if (port == OPNA_ID_PORT && id == 1 && feature_reads == 2)
        require(fm_if, "RAM IF");
    if (!frozen_clock) elapsed += 5;
    if (port == 0xa460) return feature ^ (feature_reads++ && unstable_feature);
    if (port == 0xa468) { ++fifo_reads; return 0; }
    if (port == 0x188) {
        if (index_reg == 0xff && busy_reads < busy_after_ff) {
            ++busy_reads;
            return 0x80;
        }
        if (trace_count && trace[trace_count - 1] == 0x18a0a) ++timer_reads;
        return status;
    }
    if (port == 0x18a && index_reg == 0x0e && feature == 0x40) {
        require(!fm_if && trace_count >= 2 && trace[trace_count - 2] == 0x18807,
                "boot IRQ selection");
        return 0xc0;
    }
    if (port == 0x18a) return id;
    if (port == 0x288 || port == 0x28a) {
        ++alt_reads;
        return port == 0x288 ? alt_status : alt_data;
    }
    if (port == 0x0a) return mask;
    return 0xff;
}
void outp(unsigned port, unsigned value)
{
    if (recording) {
        unsigned bank = port == OPNA_BANK1_ADDR || port == OPNA_BANK1_DATA;
        if (port == 0xa468) fifo = value;
        else if (port == OPN_ADDR || port == OPNA_BANK1_ADDR) selected[bank] = value;
        else if (port == OPN_DATA || port == OPNA_BANK1_DATA) {
            registers[bank][selected[bank]] = value;
            if (!bank && selected[0] == 0x28 && value < 8) keys &= ~(1u << value);
            else if (!bank && selected[0] == 0x28) keys |= 1u << (value & 7);
        } else require(0, "unexpected quiet port");
        return;
    }
    ++writes;
    if (port == OPNA_ID_PORT) {
        require(fm_if && feature_reads == 3 && (feature >> 4) == 4, "RAM gate");
        if (!active) {
            require(value == (feature | 1), "RAM enable");
            ram_id = feature;
            active = 1;
        } else {
            require(active == 4 && irq_writes == 2 && value == ram_id, "RAM restore");
            active = 0;
        }
        feature = value;
        return;
    }
    if (active) {
        require(!fm_if && !polls, "RAM BRDY");
        if (port == OPNA_BANK1_ADDR) ram_reg = value;
        else if (port == OPNA_BANK1_DATA) ram_data(1, value);
        else if (port == OPN_ADDR) require(value == 0x29, "RAM IRQ register");
        else require(port == OPN_DATA && !value && active == (irq_writes++ ? 4 : 1),
                     "RAM IRQ policy");
        return;
    }
    require(port != OPNA_BANK1_ADDR && port != OPNA_BANK1_DATA, "RAM disabled");
    require(port != 0x288 && port != 0x28a, "alternate write");
    if (port == 0x188 || port == 0x18a) {
        require(trace_count < 16, "excess primary writes");
        trace[trace_count++] = (port << 8) | value;
    }
    if (port == 0x188) index_reg = value;
    if (port == 0x18a && index_reg == 0x27) {
        status = ticks && value == 0x0a ? 2 : 0;
        if (fail_stop && value == 0x30) status = 0x80;
    }
    if (port == 0x18a && index_reg == 0x29 && ++restores == 2 && fail_restore)
        status = 0x80;
    if (port == 0x0a || port == 2) {
        ++imr_writes;
        if (port == 0x0a) mask = value;
    }
}

static struct module_record module = {.text = 1, .text_size = 0xfffffffe};
static int start(void)
{
    return fm_start(&module, (u32)(uptr)fm_module_init, 0);
}
static void reset(void)
{
    require(fm_detach(&module), "detach");
    require(!active && fm_if, "RAM exit");
    capacity = fixed = trials = transfers = phase = polls = irq_writes = 0;
    hole = 8;
    boot_probe = (struct fm_probe_record){0};
    trace_count = writes = reads = elapsed = alt_reads = imr_writes = restores = 0;
    index_reg = busy_after_ff = busy_reads = timer_reads = frozen_clock = 0;
    fm_irq12_released = fm_irq12_blocked = unstable_feature = feature_reads = fifo_reads = 0;
    status = id = alt_status = alt_data = feature = 0xff;
}
static void check_opna_wait(unsigned delay, int frozen)
{
    reset();
    frozen_clock = frozen;
    busy_after_ff = delay;
    status = 0;
    id = 1;
    struct fm_probe_record record = {0};
    unsigned flags = irq_save();
    opn_probe_once(&record, 0, 0, sys_time_now);
    irq_restore(flags);
    /* Native write sequence and sample boundary from main d15296e91. */
    if (delay == 10000) {
        require(record.native_model == OPN_PROBE_UNKNOWN &&
                busy_reads == delay && trace_count == 1 && trace[0] == 0x188ff,
                "poll boundary");
        require(!record.contained, "unconfirmed stop");
    } else {
        require(record.native_model == OPN_PROBE_OPNA && record.contained &&
                busy_reads == delay && trace_count == 3 && trace[0] == 0x188ff &&
                trace[1] == 0x18827 && trace[2] == 0x18a30, "poll boundary");
    }
}
static void check_board(unsigned value, enum opn_probe_result expected)
{
    reset();
    feature = value;
    require(!start() && boot_probe.bank[0].model == expected,
            expected == OPN_PROBE_ABSENT ? "CS4231-only open bus" : "FM board open bus");
}

static void check_registered_bus(unsigned line, unsigned board, int unstable,
                                 unsigned primary_data, unsigned alternate, int absent)
{
    reset();
    require(platform_irq_reserved(12), "initial IRQ12 topology");
    require(!irq_register(line, sound_irq, 0, IRQ_F_SHARED), "candidate registration");
    writes = imr_writes = 0;
    feature = board;
    unstable_feature = unstable;
    id = primary_data;
    alt_data = alternate;
    require(!start() && boot_probe.native_model == OPN_PROBE_ABSENT, "registered native absence");
    require(!writes && !imr_writes, "registered IRQ write");
    if (absent && !boot_probe.bank[0].model && !boot_probe.bank[1].model)
        require(0, "registered open bus: 0188=0 0288=0");
    enum opn_probe_result expected = absent ? OPN_PROBE_ABSENT : OPN_PROBE_UNKNOWN;
    require(boot_probe.bank[0].model == expected && boot_probe.bank[1].model == expected &&
            platform_irq_reserved(12) == !absent, "registered bus evidence");
    require(!irq_unregister(line, sound_irq, 0), "candidate unregister");
}

static void check_ram(unsigned bytes, unsigned missing, int constant, unsigned expected_trials)
{
    reset();
    status = 0;
    id = 1;
    feature = 0x40;
    capacity = bytes;
    hole = missing;
    fixed = constant;
    trials_before_attach = expected_trials;
    int full = bytes == sizeof(memory) && missing == 8 && !constant;
    require(!start() && registered == OPN_PROBE_OPNA && !active && feature == 0x40 &&
            boot_probe.irq12 && !imr_writes && fifo_reads == 1 && irq_writes == 2, "RAM board");
    require(boot_probe.adpcm_256k == full && trials == expected_trials &&
            transfers == 9 + 3 * (trials - 9), "RAM result");
    SND2_ChipCaps caps;
    require(!opn_chip_backend.caps(attached, &caps) && !!(caps.flags & SND2_CHF_ADPCM) == full &&
            caps.adpcm_bytes == full * 262144u && (caps.flags & SND2_CHF_RHYTHM), "RAM caps");
    require(fm_detach(&module), "RAM detach");
    reads = writes = 0;
    require(!start() && !reads && !writes && boot_probe.adpcm_256k == full, "RAM reattach");
}

void _start(void)
{
    check_ram(262144, 8, 0, 18);
    check_ram(0, 8, 0, 10);
    for (unsigned bytes = 32768; bytes < 262144; bytes *= 2)
        check_ram(bytes, 8, 0, 10);
    for (unsigned i = 0; i < 8; ++i)
        check_ram(262144, i, 0, 10 + i);
    check_ram(262144, 8, 1, 11);
    check_opna_wait(410, 0);
    check_opna_wait(9999, 1);
    check_opna_wait(10000, 1);
    reset();
    require(!start() && boot_probe.bank[0].model == OPN_PROBE_ABSENT &&
            boot_probe.bank[1].model == OPN_PROBE_ABSENT, "open bus");
    require(!boot_probe.feature_port && !boot_probe.bank[0].chip_id_port, "open ID");
    reset();
    for (unsigned board = 2; board <= 3; ++board) {
        reset();
        status = 0;
        id = 1;
        feature = board << 4;
        require(!start() && registered == OPN_PROBE_OPNA && !attached->is86 &&
                !trials && !fifo_reads, "73 excluded");
    }
    check_board(0x73, OPN_PROBE_ABSENT);
    check_board(0x70, OPN_PROBE_ABSENT);
    check_board(0x41, OPN_PROBE_UNKNOWN);
    check_board(0x51, OPN_PROBE_UNKNOWN);
    reset();
    feature = 0x51;
    alt_status = 0;
    require(!start() && boot_probe.bank[1].model == OPN_PROBE_UNKNOWN,
            "alternate-only board");
    writes = 0;
    require(fm_diag_irq_setting() == OS32_ERR_NOTFOUND && !writes &&
            !diag_closes, "alternate-only diagnostic");
    check_board(0x81, OPN_PROBE_UNKNOWN);
    check_board(0x60, OPN_PROBE_UNKNOWN);
    reset();
    status = 4;
    require(!start() && boot_probe.bank[0].model == OPN_PROBE_UNKNOWN, "unknown first");
    reset();
    status = 0;
    require(!start() && !registered, "missing timer transition");
    require(timer_reads == 10001 && boot_probe.contained, "timer poll limit");
    reset();
    status = alt_status = 0; /* Multimedia Orchestra OPL3 returns 00h/FFh. */
    ticks = 1;
    feature = 0x51;
    require(!start() && registered == OPN_PROBE_OPN, "native timer attach");
    static const unsigned native_trace[] = {
        0x188ff, 0x18827, 0x18a30, 0x18826, 0x18aff, 0x18829, 0x18a00,
        0x18827, 0x18a0a, 0x18827, 0x18a30, 0x18829, 0x18a00
    };
    require(trace_count == sizeof(native_trace) / sizeof(native_trace[0]), "native write count");
    for (unsigned i = 0; i < trace_count; ++i)
        require(trace[i] == native_trace[i], "native write sequence");
    require(boot_probe.bank[0].model == OPN_PROBE_PRESENT &&
            boot_probe.bank[1].model == OPN_PROBE_UNKNOWN, "alternate response");
    require(!boot_probe.bank[0].chip_id_port && !boot_probe.feature_port, "unverified ID");
    reset();
    status = 2; /* A stale flag must be cleared before observing a new edge. */
    ticks = 1;
    feature = 0xff;
    require(!start() && registered == OPN_PROBE_OPN && boot_probe.contained &&
            !status && timer_reads && !fifo_reads, "26K Timer B");
    for (unsigned i = 0; i < trace_count; ++i)
        require(trace[i] != 0x18829, "26K OPNA register");
    reset();
    alt_data = 0;
    require(!start() && boot_probe.bank[1].model == OPN_PROBE_UNKNOWN, "alternate data");
    reset();
    status = 0;
    id = 1;
    feature = 0x41;
    trials_before_attach = 10;
    require(!start() && registered == OPN_PROBE_OPNA && boot_probe.bank[0].chip_id == 1 &&
            boot_probe.bank[0].chip_id_port == 0x18a && boot_probe.feature_id == feature &&
            boot_probe.feature_port == 0xa460 && boot_probe.fifo_port == 0xa468, "verified IDs");
    recording = 1;
    keys = 0x77;
    fifo = 0xb0;
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned reg = 0; reg < 256; ++reg) registers[bank][reg] = 255;
    require(!opn_chip_backend.quiet(attached), "reset failed");
    require(!keys && !fifo, "FM keys or FIFO active");
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned slot = 0; slot < 4; ++slot)
            for (unsigned ch = 0; ch < 3; ++ch)
                require(registers[bank][0x40 + slot * 4 + ch] == 127, "operator TL");
    for (unsigned ch = 0; ch < 3; ++ch)
        require(!registers[0][8 + ch], "SSG volume");
    require(registers[0][0x10] == 0xbf && !registers[1][0], "rhythm or ADPCM");
    recording = 0;
    reset();
    status = 0;
    id = 1;
    feature = 0x81;
    require(!start() && registered == OPN_PROBE_OPNA &&
            boot_probe.feature_port == 0xa460 && boot_probe.feature_id == feature,
            "118 feature ID");
    require(!fifo_reads && !boot_probe.fifo_port, "118 FIFO access");
    diag_busy = 1;
    require(fm_diag_irq_setting() == OS32_ERR_BUSY && !setting_reads && !diag_closes,
            "busy diagnostic selection");
    diag_busy = 0;
    mixer_error = 1;
    require(fm_diag_irq_setting() == OS32_ERR_IO && !setting_reads && diag_closes == 1,
            "unknown basic index");
    mixer_error = 0;
    outp(OPN_ADDR, OPN_REG_TIMER_CTRL); /* An intervening reset selected 27h. */
    id = 0x80;
    require(fm_diag_irq_setting() == 2 && setting_reads == 1 &&
            index_reg == SSG_REG_MIXER, "restore basic index");
    outp(OPN_ADDR, OPN_REG_TIMER_B); /* BIOS I/O between exclusive windows. */
    id |= 0x3f;
    require(fm_diag_irq_setting() == 2 && setting_reads == 2 &&
            diag_closes == 3, "joystick input changed wiring");
    trace_count = 0;
    restore_error = 1;
    require(fm_diag_irq_setting() == OS32_ERR_IO && diag_closes == 4, "diagnostic restore failure");
    restore_error = 0;
    require(fm_quiesce(&module) && fm_detach(&module), "lifecycle");
    reads = writes = 0;
    require(!start() && registered == OPN_PROBE_OPNA && !reads && !writes, "reattach");
    reset();
    require(!irq_register(10, sound_irq, 0, IRQ_F_SHARED), "register IRQ10");
    imr_writes = 0;
    status = 0;
    require(!start() && registered == OPN_PROBE_OPN, "registered native attach");
    require(!imr_writes && !alt_reads && !boot_probe.bank[0].model &&
            !boot_probe.bank[1].model, "registered IRQ");
    require(platform_irq_reserved(12), "native IRQ12 reservation");
    require(!irq_unregister(10, sound_irq, 0), "unregister IRQ10");
    check_registered_bus(10, 0x73, 0, 0xff, 0xff, 1);
    check_registered_bus(3, 0x73, 0, 0xff, 0xff, 1);
    check_registered_bus(10, 0xff, 0, 0xff, 0xff, 1);
    check_registered_bus(10, 0x73, 0, 0xff, 0, 0);
    check_registered_bus(10, 0x73, 1, 0xff, 0xff, 0);
    check_registered_bus(10, 0x41, 0, 0xff, 0xff, 0);
    check_registered_bus(10, 0x73, 0, 0, 0xff, 0);
    reset();
    status = 0;
    mask = 0;
    feature = 0x51;
    fail_restore = 1;
    require(start() && !boot_probe.contained && !fm_quiesce(&module), "restore timeout");
    require(mask == 0x10, "IRQ12 isolation");
    /* Exercise a second failing start while the physical latch persists. */
    boot_probe = (struct fm_probe_record){0};
    trace_count = 0;
    status = 0;
    fail_restore = 0;
    fail_stop = 1;
    require(start() && !boot_probe.contained && !fm_detach(&module), "first stop timeout");
    irq_enable(12); /* same physical PIC entry used by V86 enter */
    require(mask & 0x10, "IRQ12 reopened");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
    __builtin_unreachable();
}
