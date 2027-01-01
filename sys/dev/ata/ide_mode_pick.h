#ifndef IDE_MODE_PICK_H
#define IDE_MODE_PICK_H

static inline u8 ide_mode_pick(int drive, int kind, u16 mask, u8 base)
{
    for (int m = ide_bus_mode_max(drive, kind); m >= 0; --m)
        if (mask & (1u << m)) return base | m;
    return 0;
}

static inline u8 ide_mode_code(int drive, const u16 *w)
{
    if (!(w[53] & 2) || !(w[49] & 0x100)) return 0;
    if (w[53] & 4) {
        u16 allowed = (w[93] & 0xe000) == 0x6000 ? 0x7f : 7;
        u8 code = ide_mode_pick(drive, IDE_XFER_UDMA, w[88] & allowed, 0x40);
        if (code) return code;
    }
    return ide_mode_pick(drive, IDE_XFER_MWDMA, w[63] & 7, 0x20);
}

#endif
