/* ATA/ATAPI-6 SET FEATURES transfer mode codes. */
static struct ide_mode_state { u8 pio, dma; } drive_mode[IDE_MAX_DRIVES];

static int ide_dma_on(int drive)
{
    return ide_bus_mode_max(drive, IDE_XFER_MWDMA) >= 0 && drive_mode[drive].dma;
}

static u8 ide_mode_pick(int drive, int kind, u16 mask, u8 base)
{
    for (int m = ide_bus_mode_max(drive, kind); m >= 0; --m)
        if (mask & (1u << m)) return base | m;
    return 0;
}

static void ide_mode_identify(int drive, const u16 *w)
{
    struct ide_mode_state *s = &drive_mode[drive];
    if (ide_bus_mode_max(drive, IDE_XFER_MWDMA) < 0) return;
    s->pio = s->dma = 0;
    if (!(w[53] & 2)) return;
    s->pio = ide_mode_pick(drive, IDE_XFER_PIO, (w[64] & 3) << 3, 0x08);
    if (!(w[49] & 0x100) || drive_info[drive].phys_sector_size != SYS_HDD_SECTOR_SIZE ||
        ide_addr_mode(&drive_geom[drive], 0, 0, 0) != IDE_AMODE_LBA28) return;
    if (w[53] & 4) {
        u16 allowed = (w[93] & 0xe000) == 0x6000 ? 0x7f : 7;
        s->dma = ide_mode_pick(drive, IDE_XFER_UDMA, w[88] & allowed, 0x40);
    }
    if (!s->dma) s->dma = ide_mode_pick(drive, IDE_XFER_MWDMA, w[63] & 7, 0x20);
}

static void ide_mode_apply(int drive, int kind, u8 *code)
{
    if (!*code) return;
    ide_bus_out(IDE_REG_ERROR, 3);
    ide_bus_out(IDE_REG_SECT_CNT, *code);
    ide_bus_out(IDE_REG_STATUS, IDE_CMD_SET_FEATURES);
    ide_pio_settle();
    if (ide_pio_finish(IDE_PROBE_BSY_MS) != IDE_OK) {
        *code = 0;
        return;
    }
    ide_bus_mode_set(drive, kind, *code & 7);
}

static void ide_mode_prepare(int drive)
{
    struct ide_mode_state *s = &drive_mode[drive];
    if (ide_bus_mode_max(drive, IDE_XFER_MWDMA) < 0) return;
    ide_mode_apply(drive, IDE_XFER_PIO, &s->pio);
    ide_mode_apply(drive, s->dma & 0x40 ? IDE_XFER_UDMA : IDE_XFER_MWDMA, &s->dma);
}
