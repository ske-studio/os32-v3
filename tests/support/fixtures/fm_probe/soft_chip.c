#include "soft_opna_contract.h"
#include "snd2_int.h"
#include "vfs.h"

static int busy, pack, supplies, drains, aborts;
static unsigned address, data;
int res_owner_get(void) { return 1; }
void *kmemcpy(void *d, const void *s, u32 n)
{
    for (u32 i = 0; i < n; ++i) ((u8 *)d)[i] = ((const u8 *)s)[i];
    return d;
}
int vfs_stat(const char *path, OS32_Stat *st) { return pack ? 0 : -1; }
int soft_opna_open(struct soft_opna *fm)
{
    if (busy) return OS32_ERR_BUSY;
    fm->opened = 1;
    fm->pack_phys = pack;
    return 0;
}
void soft_opna_release(struct soft_opna *fm) {}
int soft_opna_finish(struct soft_opna *fm, int normal)
{
    if (fm->opened) {
        if (normal) ++drains;
        else ++aborts;
    }
    fm->opened = 0;
    return 0;
}
int soft_opna_supply(struct soft_opna *fm) { ++supplies; return 0; }
int soft_opna_write(struct soft_opna *fm, unsigned reg, unsigned val)
{
    address = reg;
    data = val;
    return 2;
}
int soft_opna_read(struct soft_opna *fm, unsigned reg, int status, unsigned *val)
{
    *val = status && reg == 0x100 ? 42 : 0;
    return 0;
}

void _start(void)
{
    SND2_DevInfo info;
    SND2_ChipCaps caps;
    SND2_RegW w = {1, 8, 73, 0};
    u32 h;
    soft_opna_register();
    int ok = !snd2_chip_dev_info(0, &info) && (info.flags & SND2_DEV_SOFT_CPU) &&
        !snd2_chip_caps(info.dev, &caps, sizeof caps) && caps.chip == SND2_CHIP_OPNA &&
        caps.flags == (SND2_CHF_TIMER | SND2_CHF_ADPCM) && caps.adpcm_bytes == 0x40000;
    pack = busy = 1;
    ok = ok && snd2_chip_open(info.dev, &h) == OS32_ERR_BUSY;
    busy = 0;
    ok = ok && !snd2_chip_open(info.dev, &h) && !snd2_chip_caps(info.dev, &caps, sizeof caps) &&
        (caps.flags & SND2_CHF_RHYTHM) && snd2_chip_write(h, &w, 1) == 1 &&
        address == 0x108 && data == 73 && snd2_chip_read(h, 1, 1, 0) == 42 &&
        snd2_chip_run(h) == 2 && !supplies && !snd2_chip_run(h) && supplies == 1 &&
        !snd2_chip_close(h) && drains == 1 && !aborts && snd2_chip_run(h) == OS32_ERR_STALE &&
        !snd2_chip_open(info.dev, &h) && !snd2_chip_reset(h) && !snd2_chip_close(h) &&
        drains == 1 && aborts == 1;
    if (!ok) {
        static const char msg[] = "virtual OPNA chip contract";
        __asm__ volatile("int $0x80" :: "a"(4), "b"(2), "c"(msg), "d"(sizeof msg - 1));
    }
    __asm__ volatile("int $0x80" :: "a"(1), "b"(!ok));
    __builtin_unreachable();
}
