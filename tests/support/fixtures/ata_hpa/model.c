#include "dev.h"
#include "ide.h"
#include "ide_bus.h"
#include "../fail.h"

#define INITIAL 16514063u
#define SMALL 78165360u
#define LIMIT 268435455u
#define LARGE 586114704u

static struct disk {
    u32 native, total, extended;
    u8 previous, commands[8];
    unsigned count;
} disks[2];
static unsigned unit, word, scenario, controls, writes, logs, transfers;
static u8 regs[8], status, error, values[11];
static u32 trace[12000], pos;

static void record(unsigned reg, unsigned value)
{
    FAIL_IF(pos >= sizeof(trace) / sizeof(trace[0]), "trace-overflow");
    trace[pos++] = (reg << 16) | value;
}

void kprintf(u8 attr, const char *fmt, ...)
{
    if (unit < 2 && !error && disks[unit].total == INITIAL)
        FAIL_IF(disks[unit].previous == 0xf8 || disks[unit].previous == 0x27,
                "log-between-commands");
    if (__builtin_strncmp(fmt, "[ide] hd", 8) == 0) {
        if (scenario == 7)
            FAIL_IF(__builtin_strncmp(fmt, "[ide] hd%d: drive limit kept", 28), "refusal");
        ++logs;
    }
}

u32 tick_clock_ms(void) { static u32 ms; return ++ms; }
void model_select(int bank) { unit = bank * 2; record(9, bank); }

u8 model_in(int reg)
{
    u8 v = unit >= 2 ? 0xff : reg >= 7 ? status : reg == 1 ? error : regs[reg];
    record(reg, v);
    return v;
}

static void reject(u8 reason)
{
    status = 1;
    error = reason;
}

static void command(u8 cmd)
{
    struct disk *d = &disks[unit];
    u8 prev = d->previous;
    d->previous = cmd;
    status = error = 0;
    if (cmd == 0xec) {
        word = 0;
        if (d->total) status = 8;
        return;
    }
    if (cmd == 0x20 || cmd == 0x30) {
        status = 8;
        return;
    }
    FAIL_IF(d->count >= sizeof(d->commands), "extra-command");
    d->commands[d->count++] = cmd;
    if (!(regs[6] & 0x40)) return reject(4);
    if (cmd == 0xf8 || cmd == 0x27) {
        if ((scenario == 11 && cmd == 0xf8) || (scenario == 12 && cmd == 0x27))
            return reject(4);
        u32 last = cmd == 0xf8 && d->native > LIMIT ? LIMIT - 1 : d->native - 1;
        regs[3] = last;
        regs[4] = last >> 8;
        regs[5] = last >> 16;
        regs[6] = (regs[6] & 0xf0) | ((last >> 24) & 15);
        return;
    }

    int ext = cmd == 0x37;
    FAIL_IF(!ext && cmd != 0xf9, "unexpected-command");
    FAIL_IF(writes != (ext ? 11 : 6), "taskfile-length");
    if (values[0] || values[1] || (ext && (values[5] || values[6]))) {
        reject(4);
        FAIL("volatile-only");
    }
    u32 last = regs[3] | (regs[4] << 8) | (regs[5] << 16);
    if (ext) {
        FAIL_IF(values[3] || values[4] || (regs[6] & 15), "ext-high");
        last |= (u32)values[2] << 24;
    } else last |= (u32)(regs[6] & 15) << 24;
    if (scenario == 6) { status = 0x80; return; }
    if (scenario == 10) return reject(0x40);
    if (prev != (ext ? 0x27 : 0xf8) || last >= d->native ||
        ext != (d->native == LARGE) || scenario == 7) return reject(4);
    d->total = d->extended = last + 1;
}

void model_out(int reg, u8 value)
{
    record(16 + reg, value);
    if (reg == 8) {
        FAIL_IF(value != 2 || ++controls > 1, "device-control");
        return;
    }
    if (reg == 6) unit = (unit & 2) | ((value >> 4) & 1);
    FAIL_IF(unit >= 2, "missing-bank");
    regs[reg] = value;
    if (reg == 7) {
        command(value);
        writes = 0;
    } else if (disks[unit].previous == 0xf8 || disks[unit].previous == 0x27) {
        if (reg == 6 && !writes) return;
        FAIL_IF(writes >= 11 || (reg != (int)(writes % 5 + 1) &&
                !(reg == 6 && (writes == 5 || writes == 10))), "taskfile-order");
        values[writes++] = value;
    }
}

u16 model_word(void)
{
    struct disk *d = &disks[unit];
    u16 v = 0;
    switch (word++) {
    case 1: v = 16383; break;
    case 3: v = 16; break;
    case 6: v = 63; break;
    case 49: v = 0x200; break;
    case 60: v = d->total; break;
    case 61: v = d->total >> 16; break;
    case 82: v = scenario == 5 ? 0x4200 : 0x7c6b; break;
    case 83: v = 0x7f09; break;
    case 100: v = d->extended; break;
    case 101: v = d->extended >> 16; break;
    case 255: status = 0; break;
    }
    record(0, v);
    return v;
}

void model_data(int write)
{
    transfers |= 1u << write;
    status = 0;
}

int probe(void)
{
    /* Each process starts with a fresh boot latch. */
    int bytes;
    __asm__ volatile("int $0x80" : "=a"(bytes) : "0"(3), "b"(0), "c"(&scenario), "d"(1) : "memory");
    FAIL_IF(bytes != 1, "scenario");
    dev_init();
    int large = scenario == 2 || scenario == 3 || scenario == 7 || scenario == 12;
    u32 total = scenario == 3 ? LIMIT : scenario == 4 ? SMALL : INITIAL;
    disks[0] = (struct disk){large ? LARGE : SMALL, total, scenario == 3 ? LARGE : total};
    if (scenario == 9) disks[1] = disks[0];
    int n = scenario == 9 ? 2 : 1;
    FAIL_IF(ide_detect_devices() != n || controls != 1, "detect");
    int lifted = TEST_LIFT && (scenario == 1 || scenario == 2 || scenario == 8 || scenario == 9);
    u32 expected = lifted ? (large ? LIMIT : SMALL) : total;
    for (int i = 0; i < n; ++i) {
        struct disk *d = &disks[i];
        unsigned count = !TEST_LIFT || scenario == 5 ? 0 :
                         scenario == 3 || scenario == 4 || scenario == 11 ? 1 :
                         scenario == 12 ? 3 : large ? 4 : 2;
        const u8 seq[] = {0xf8, 0xf9, 0x27, 0x37};
        FAIL_IF(scenario == 3 && d->count != count, "no-shrink");
        FAIL_IF(d->count != count, "command-count");
        for (unsigned j = 0; j < count; ++j)
            FAIL_IF(d->commands[j] != seq[j], "command-order");
        FAIL_IF(!dev_raw_disk(i) || dev_raw_disk(i)->total_sects != expected ||
                d->total != expected || d->extended != (scenario == 3 ? LARGE : expected),
                "capacity");
    }
    FAIL_IF(logs != (!TEST_LIFT || scenario == 3 || scenario == 4 ||
                     scenario == 5 || scenario == 11 ? 0 : n), "boot-log");
    if (scenario == 7) {
        Device *d = dev_raw_disk(0);
        u8 buf[512] = {0};
        FAIL_IF(d->blk_write_u32(d, 0, 1, buf) || d->blk_read_u32(d, 0, 1, buf) ||
                transfers != 3, "frozen-io");
    }
    if (scenario == 8 || scenario == 5) {
        unsigned first = pos;
        controls = disks[0].count = 0;
        FAIL_IF(ide_detect_devices() != 1 || disks[0].count ||
                dev_raw_disk(0)->total_sects != expected, "redetect");
        if (scenario == 5) {
            FAIL_IF(pos != first * 2, "unsupported-length");
            for (unsigned i = 0; i < first; ++i)
                FAIL_IF(trace[i] != trace[first + i], "unsupported-io");
        }
    }
    return 0;
}
