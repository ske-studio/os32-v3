/* Poll the channel without touching the ATA bus during transfer. */
static int ide_dma_read(int drive, const IdeAddr *a, u32 sectors, void *dst)
{
    u32 bytes = sectors * SYS_HDD_SECTOR_SIZE;
    ide_select_drive(drive);
    int ret = ide_wait_bsy(IDE_IO_TIMEOUT_MS);
    if (ret == IDE_OK) {
        ide_set_addr(a, (u8)sectors);
        ide_bus_out(IDE_REG_STATUS, IDE_CMD_READ_DMA);
        ide_pio_settle();
        ide_bus_dma_start(bytes);
        IdeWait wait = ide_wait_start(IDE_EARLY_PHASE_POLLS);
        while (ide_bus_dma_active()) {
            if (!ide_wait_pending(&wait, IDE_IO_TIMEOUT_MS)) {
                ret = IDE_ERR_TIMEOUT;
                break;
            }
        }
        if (ret == IDE_OK) ret = ide_pio_finish(IDE_IO_TIMEOUT_MS);
    }
    return ide_bus_dma_stop(ret == IDE_OK ? dst : 0, bytes) ? IDE_ERR_IO : ret;
}

static int ide_command(int drive, const IdeAddr *a, u32 sectors, void *rd, const void *wr)
{
    if (rd && !wr && ide_dma_on(drive)) {
        int ret = ide_dma_read(drive, a, sectors, rd);
        if (ret == IDE_OK) return IDE_OK;
        drive_dma[drive] = 0;
        /* Error bit 7 = interface CRC; valid when Status has no BSY. */
        u8 status = ide_bus_alt(), error = ide_bus_in(IDE_REG_ERROR);
        kprintf(KLOG_ATTR, "[ide] drive%d DMA failed rc=%d status=%02x error=%02x, retry PIO\n",
                drive, ret, status, error);
    }
    return ide_pio_command(drive, a, sectors, rd, wr);
}
