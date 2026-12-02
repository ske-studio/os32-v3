#include "soft_opna_contract.h"
#include "sys/hal/sound/snd2_int.h"
#include "vfs.h"

static struct soft_opna session;
static unsigned pending;

static int caps(void *ctx, SND2_ChipCaps *out)
{
    struct soft_opna *fm = ctx;
    OS32_Stat st;
    out->clock_hz = 7987200;
    out->chip = SND2_CHIP_OPNA;
    out->fm_ch = 6;
    out->ssg_ch = 3;
    out->banks = 2;
    out->adpcm_bytes = 0x40000;
    out->flags = SND2_CHF_TIMER | SND2_CHF_ADPCM;
    if (fm->opened ? fm->pack_phys != 0 : !vfs_stat("/sys/share/mucom88/rhythm.pak", &st))
        out->flags |= SND2_CHF_RHYTHM;
    out->rhythm_ch = out->flags & SND2_CHF_RHYTHM ? 6 : 0;
    return 0;
}

static int chip_open(void *ctx)
{
    session = (struct soft_opna){0};
    pending = 0;
    int rc = soft_opna_open(ctx);
    if (rc) soft_opna_release(ctx);
    return rc;
}

static int chip_write(void *ctx, const SND2_RegW *w, u32 n)
{
    for (u32 i = 0; i < n; ++i)
        pending |= soft_opna_write(ctx, 256 * w[i].bank + w[i].reg, w[i].val);
    return n;
}

static int chip_read(void *ctx, u32 bank, u32 what, u32 reg)
{
    unsigned value;
    pending |= soft_opna_read(ctx, 256 * bank + reg, what == 1, &value);
    return value;
}

static int chip_run(void *ctx)
{
    if (pending) {
        unsigned edge = pending;
        pending = 0;
        return edge;
    }
    if (!session.opened) return OS32_ERR_INVAL;
    return soft_opna_supply(ctx);
}

static int quiet(void *ctx)
{
    pending = 0;
    return soft_opna_finish(ctx, 0);
}

static int chip_close(void *ctx)
{
    int rc = soft_opna_finish(ctx, 1);
    soft_opna_release(ctx);
    return rc;
}

void soft_opna_register(void)
{
    static const SndChipBackend backend = {
        .abi = SND_HAL2_ABI, .caps = caps, .open = chip_open, .close = chip_close,
        .write = chip_write, .read = chip_read, .quiet = quiet
    };
    SND2_DevInfo info = {.kind = SND2_KIND_FM, .flags = SND2_DEV_SOFT_CPU,
                         .driver = "soft_opna", .name = "OPNA"};
    int dev = snd2_chip_register(&backend, &session, &info);
    if (dev >= 0) snd2_chip_set_run(dev, chip_run);
}
