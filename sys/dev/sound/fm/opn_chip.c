/* AV_HAL_DESIGN, addendum 2 §§2,5. PC9800Bible §2-13 bus waits;
 * Yamaha YM2608 Application Manual §2-8-3 and BSD ymfm (C0 findings). */
#include "opn_chip.h"
#include "fm_module.h"
#include "fm.h"
#include "io.h"
#include "os32_opna/opna_kernel.h"

static u8 timer_control, timer_flags;

static unsigned banks(const struct opn_chip *c)
{
    return c->model == OPN_PROBE_OPNA ? 2 : c->model == OPN_PROBE_OPN;
}

static int ready(void)
{
    for (unsigned n = 0; n < 10000; ++n)
        if (!(inp(OPN_STATUS) & OPN_BUSY))
            return 1;
    return 0;
}

/* Serialize both halves of the selected bank's address/data transaction. */
static int opn_write_checked(unsigned bank, u8 reg, u8 value)
{
    unsigned flags = irq_save();
    int ok = ready();
    if (ok) {
        outp(bank ? OPNA_BANK1_ADDR : OPN_ADDR, reg);
        io_wait_n(6);
        ok = ready();
        if (ok) {
            outp(bank ? OPNA_BANK1_DATA : OPN_DATA, value);
            io_wait_n(20);
            if (!bank && reg == OPN_REG_TIMER_CTRL) {
                timer_control = value & ~0x30;
                timer_flags &= ~(value >> 4);
            }
        }
    }
    irq_restore(flags);
    return ok;
}

static int chip_write(void *ctx, const SND2_RegW *w, u32 n)
{
    struct opn_chip *c = ctx;
    int start = 0;
    unsigned count = banks(c);
    if (!count || n > 256 || (!w && n))
        return OS32_ERR_INVAL;
    for (u32 i = 0; i < n; ++i)
        if (w[i].bank >= count)
            return OS32_ERR_INVAL;
    for (u32 i = 0; i < n; ++i) {
        u8 reg = w[i].reg, value = w[i].val;
        if (c->state && w[i].bank && reg <= 0x10) {
            if (!reg && (value & 0x80) && !c->streaming) {
                int rc = fm_adpcm_prepare(c);
                if (rc < 0) return rc;
                start = 1;
            }
            unsigned flags = irq_save();
            opna_b_write(c->state, 0x100 + reg, value);
            irq_restore(flags);
            continue;
        }
        if (!w[i].bank) {
            if (reg == 0x0e || reg == 0x0f)
                continue;
            if (reg == SSG_REG_MIXER)
                value = (value & 0x3f) | SSG_MIXER_IO_FLAG;
            if (reg == 0x29 && count == 2)
                value &= ~3u;
            if (reg == OPN_REG_TIMER_CTRL && count == 1 && c->shared_irq)
                value &= ~0x0cu;
        }
        if (!opn_write_checked(w[i].bank, reg, value))
            return i;
        if (!w[i].bank && reg == 0x29 && count == 2)
            c->shared->irq_shadow = value;
    }
    if (start) {
        int rc = snd2_stream_start(c->stream);
        if (rc < 0) return rc;
    }
    return n;
}

static int chip_read(void *ctx, u32 bank, u32 what, u32 reg)
{
    if (bank >= banks(ctx) || (what != 1 && what != 2))
        return OS32_ERR_INVAL;
    struct opn_chip *c = ctx;
    unsigned addr = bank ? OPNA_BANK1_ADDR : OPN_ADDR;
    if (what == 1) {
        unsigned flags = irq_save();
        int value = inp(addr) | timer_flags;
        if (bank && c->state)
            value = (value & OPN_BUSY) | opna_b_status(c->state, value & 3);
        irq_restore(flags);
        return value;
    }
    if (reg > 255)
        return OS32_ERR_INVAL;
    unsigned flags = irq_save();
    int value = OS32_ERR_IO;
    if (bank && c->state && reg <= 0x10)
        value = opna_b_read(c->state, 0x100 + reg);
    else if (ready()) {
        outp(addr, reg);
        io_wait_n(6);
        if (ready())
            value = inp(bank ? OPNA_BANK1_DATA : OPN_DATA);
    }
    irq_restore(flags);
    return value;
}

static int chip_quiet(void *ctx)
{
    unsigned count = banks(ctx);
    struct opn_chip *chip = ctx;
    if (chip->state) fm_adpcm_quiet(chip);
    if (chip->fifo_port && !chip->shared->pcm)
        outp(chip->fifo_port, 0); /* Stop playback and disable/ack FIFO IRQ. */
    if (!count)
        return OS32_ERR_IO;
    for (unsigned bank = 0; bank < count; ++bank)
        for (unsigned ch = 0; ch < 3; ++ch)
            if (!opn_write_checked(0, OPN_REG_KEY_ONOFF, bank * 4 + ch))
                return OS32_ERR_IO;

    for (unsigned bank = 0; bank < count; ++bank)
        for (unsigned slot = 0; slot < 4; ++slot)
            for (unsigned ch = 0; ch < 3; ++ch)
                if (!opn_write_checked(bank, OPN_REG_TL + 4 * slot + ch, OPN_TL_MAX))
                    return OS32_ERR_IO;
    for (unsigned ch = 0; ch < 3; ++ch)
        if (!opn_write_checked(0, SSG_REG_VOL_A + ch, 0))
            return OS32_ERR_IO;
    if (!opn_write_checked(0, SSG_REG_MIXER, SSG_MIXER_IO_FLAG | SSG_MIXER_ALL_OFF) ||
        !opn_write_checked(0, OPN_REG_TIMER_CTRL, OPN_TIMER_STOP))
        return OS32_ERR_IO;
    if (count == 2 && (!opn_write_checked(0, 0x10, 0xbf) ||
                       !opn_write_checked(1, 0, 1) || !opn_write_checked(1, 0, 0)))
        return OS32_ERR_IO;
    return ready() ? 0 : OS32_ERR_IO;
}

/* IRQ12 also fires for timer flags on NP21/W even with 29h masked.
 * The caller holds IF clear. Preserve polling until an explicit clear. */
int opn_collect_timers(void)
{
    u8 bits = inp(OPN_STATUS) & 3;
    if (!bits) return 0;
    u8 saved = timer_flags | bits;
    opn_write_checked(0, OPN_REG_TIMER_CTRL, timer_control | (bits << 4));
    timer_flags = saved;
    return 1;
}

int opn_stop_timers(void)
{
    return opn_write_checked(0, OPN_REG_TIMER_CTRL, OPN_TIMER_STOP);
}

int opn_initialize_board(u8 shadow)
{
    return opn_stop_timers() &&
           opn_write_checked(0, 0x29, shadow & ~3u);
}

static int chip_close(void *ctx)
{
    struct opn_chip *c = ctx;
    if (c->supplement) fm_adpcm_close(c);
    c->shared->drop();
    return 0;
}

static int chip_open(void *ctx)
{
    struct opn_chip *c = ctx;
    int rc = c->shared->take();
    if (rc) return rc;
    if (c->supplement) rc = fm_adpcm_open(c);
    if (!rc) rc = chip_quiet(c);
    if (rc < 0)
        chip_close(c);
    return rc;
}

static int chip_caps(void *ctx, SND2_ChipCaps *out)
{
    struct opn_chip *c = ctx;
    unsigned count = banks(c);
    if (!count || !out)
        return OS32_ERR_INVAL;
    int opna = count == 2;
    c->supplement = opna && c->is86 && !c->adpcm_256k && fm_adpcm_output() >= 0;
    *out = (SND2_ChipCaps){
        .size = sizeof(*out), .kind = SND2_KIND_FM,
        .chip = opna ? SND2_CHIP_OPNA : SND2_CHIP_OPN,
        .clock_hz = opna ? OPNA_CLOCK_HZ : OPN_CLOCK_HZ,
        .base_port = OPN_ADDR, .id_port = opna ? OPNA_ID_PORT : 0,
        .banks = count, .fm_ch = count * 3, .ssg_ch = 3,
        .rhythm_ch = opna ? 6 : 0,
        .flags = SND2_CHF_PROBED | (opna ? SND2_CHF_RHYTHM : 0) |
                 ((opna || !c->shared_irq) ? SND2_CHF_TIMER : 0)
    };
    if (opna && c->is86 && (c->adpcm_256k || c->supplement)) {
        out->flags |= SND2_CHF_ADPCM;
        out->adpcm_bytes = OPNA_ADPCM_BYTES;
    }
    return 0;
}

const SndChipBackend opn_chip_backend = {
    .abi = SND_HAL2_ABI, .caps = chip_caps, .open = chip_open, .close = chip_close,
    .write = chip_write, .read = chip_read, .quiet = chip_quiet
};

enum {
    RAM_POINT_COUNT = 9,
    RAM_LAST_POINT = RAM_POINT_COUNT - 1,
    RAM_START_STEP = 32 * 1024 / 4, /* 32 KiB in four-byte address units */
    RAM_LAST_START = 0xffff,
    RAM_BRDY_POLL_LIMIT = 256
};

/* YM2608 external 1-bit DRAM. See BSD-3 ymfm 7c14828, ymfm_adpcm.cpp
 * 555-650, 746-817 and ymfm_opn.cpp 1236-1248. NP21/W clears flags
 * before each data operation and can signal EOS even on ordinary reads. */
static int ram_byte(int writing, u8 *value)
{
    if (!opn_write_checked(1, 0x10, 0x80))
        return 0;
    if (writing) {
        if (!opn_write_checked(1, 0x08, *value))
            return 0;
    } else {
        unsigned flags = irq_save();
        int ok = ready();
        if (ok) {
            outp(OPNA_BANK1_ADDR, 0x08);
            io_wait_n(6);
            ok = ready();
            if (ok) {
                *value = inp(OPNA_BANK1_DATA);
                io_wait_n(20);
            }
        }
        irq_restore(flags);
        if (!ok) return 0;
    }
    for (unsigned poll = 0; poll < RAM_BRDY_POLL_LIMIT; ++poll) {
        unsigned status = inp(OPNA_BANK1_ADDR);
        if (status == 0xff) return 0;
        if ((status & (OPN_BUSY | 0x08)) == 0x08) return 1;
    }
    return 0;
}

static int ram_point(unsigned point, int writing)
{
    /* Start addresses count groups of four bytes. */
    unsigned start = point == RAM_LAST_POINT ? RAM_LAST_START : point * RAM_START_STEP;
    u8 expected = 0x35 + point, value = expected;
    if (!opn_write_checked(1, 0x00, 0x01) ||
        !opn_write_checked(1, 0x10, 0x13) ||
        !opn_write_checked(1, 0x10, 0x80) ||
        !opn_write_checked(1, 0x00, writing ? 0x60 : 0x20) ||
        !opn_write_checked(1, 0x01, 0) ||
        !opn_write_checked(1, 0x02, start) ||
        !opn_write_checked(1, 0x03, start >> 8) ||
        !opn_write_checked(1, 0x04, 0xff) ||
        !opn_write_checked(1, 0x05, 0xff) ||
        !opn_write_checked(1, 0x0c, 0xff) ||
        !opn_write_checked(1, 0x0d, 0xff))
        return 0;

    /* Two dummy reads precede the first byte. */
    unsigned count = writing ? 1 : 3;
    for (unsigned i = 0; i < count; ++i)
        if (!ram_byte(writing, &value)) return 0;
    return opn_write_checked(1, 0x00, 0) &&
           opn_write_checked(1, 0x10, 0x80) && value == expected;
}

void opn_probe_ram(struct fm_probe_record *record)
{
    /* FreeBSD pcm86.c 1876-1894, A0: both sources use IRQ12. */
    struct opn_chip probe = {.model = OPN_PROBE_OPNA};
    unsigned flags = irq_save();
    int setting = chip_read(&probe, 0, 2, SSG_REG_MIXER);
    if (setting >= 0) setting = chip_read(&probe, 0, 2, 0x0e);
    record->irq12 = setting >= 0xc0;
    irq_restore(flags);
    u8 saved = inp(OPNA_ID_PORT);
    outp(OPNA_ID_PORT, saved | 1);
    int ok = opn_write_checked(0, 0x29, 0);
    /* No RAM owner at boot. Write all selects first to expose aliases. */
    for (unsigned i = 0; ok && i < RAM_POINT_COUNT; ++i)
        ok = ram_point(i, 1);
    for (unsigned i = 0; ok && i < RAM_POINT_COUNT; ++i)
        ok = ram_point(i, 0);

    ok &= opn_write_checked(1, 0x00, 0);
    ok &= opn_write_checked(1, 0x10, 0x80);
    ok &= opn_write_checked(1, 0x10, 0x1c);
    ok &= opn_write_checked(0, 0x29, 0);
    outp(OPNA_ID_PORT, saved);
    record->adpcm_256k = ok;
}
