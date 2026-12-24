/* ATA-6 §6.15, §6.20, §8.47–48. Only volatile SET MAX ADDRESS. */
#define IDE_HPA_NATIVE 0xffffffffu
#define IDE_HPA_LAST   0x0ffffffeu

static int ide_hpa_command(u8 cmd)
{
    ide_bus_out(IDE_REG_STATUS, cmd);
    ide_pio_settle();
    return ide_pio_finish(IDE_IO_TIMEOUT_MS);
}

/* 0: unchanged, 1: lifted, negative: refused. Keep each command pair adjacent. */
static int ide_set_max(int drive, u32 last_lba)
{
    u8 dev = IDE_DRVHEAD_BASE | IDE_DRVHEAD_LBA |
             (drive % IDE_DRIVES_PER_BANK ? IDE_DRVHEAD_SLAVE : 0);
    u32 before = drive_geom[drive].total;
    ide_select_drive(drive);
    if (ide_wait_bsy(IDE_IO_TIMEOUT_MS)) return 0;
    ide_bus_out(IDE_REG_DRV_HEAD, dev);
    if (ide_hpa_command(IDE_CMD_NATIVE)) return 0;

    u32 native = ide_bus_in(IDE_REG_SECT_NUM);
    native |= (u32)ide_bus_in(IDE_REG_CYL_LO) << 8;
    native |= (u32)ide_bus_in(IDE_REG_CYL_HI) << 16;
    native |= (u32)(ide_bus_in(IDE_REG_DRV_HEAD) & IDE_DRVHEAD_ADDR_MASK) << 24;
    if (last_lba == IDE_HPA_NATIVE)
        last_lba = native < IDE_HPA_LAST ? native : IDE_HPA_LAST;
    if (before >= last_lba + 1) return 0;

    IdeAddr addr = {.sect_num = last_lba, .cyl_lo = last_lba >> 8,
                    .cyl_hi = last_lba >> 16, .drv_head = dev | (last_lba >> 24)};
    ide_bus_out(IDE_REG_ERROR, 0); /* Features */
    ide_set_addr(&addr, 0);
    int rc = ide_hpa_command(IDE_CMD_SET_MAX);
    if (rc) {
        if (rc != IDE_ERR_IO ||
            (ide_bus_alt() & (IDE_ST_BSY | IDE_ST_DRQ | IDE_ST_ERR)) != IDE_ST_ERR ||
            !(ide_bus_in(IDE_REG_ERROR) & IDE_ER_ABRT)) return -1;

        ide_bus_out(IDE_REG_DRV_HEAD, dev);
        if (ide_hpa_command(IDE_CMD_NATIVE_EXT)) return -1;
        /* EXT high bytes first. No HOB access is needed for this LBA28 target. */
        ide_bus_out(IDE_REG_ERROR, 0);
        ide_bus_out(IDE_REG_SECT_CNT, 0);
        ide_bus_out(IDE_REG_SECT_NUM, last_lba >> 24);
        ide_bus_out(IDE_REG_CYL_LO, 0);
        ide_bus_out(IDE_REG_CYL_HI, 0);
        ide_bus_out(IDE_REG_ERROR, 0);
        addr.drv_head = dev;
        ide_set_addr(&addr, 0);
        if (ide_hpa_command(IDE_CMD_SET_MAX_EXT)) return -1;
    }
    if (ide_identify(drive, &drive_info[drive])) return -1;
    return drive_geom[drive].total > before ? 1 : -1;
}

int ide_hpa_lift(int drive)
{
    if (!PLATFORM_IDE_HPA_LIFT || ide_addr_mode_of(drive) != IDE_AMODE_LBA28 ||
        !(drive_geom[drive].w82 & IDE_ID_HPA)) return 0;
    u32 before = drive_geom[drive].total;
    int rc = ide_set_max(drive, IDE_HPA_NATIVE);
    if (rc > 0)
        kprintf(KLOG_ATTR, "[ide] hd%d: %u -> %u sectors (drive limit lifted until power off)\n",
                drive, before, drive_geom[drive].total);
    if (rc < 0)
        kprintf(KLOG_ATTR, "[ide] hd%d: drive limit kept at %u sectors (err=%02x)\n",
                drive, before, ide_bus_in(IDE_REG_ERROR));
    return rc > 0;
}
