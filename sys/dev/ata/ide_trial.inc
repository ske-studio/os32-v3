/* THROWAWAY: one-shot DMA read check. Reads only; the command issues no ATA write. */
#include "sys.h"
#include "kstring.h"
#include "sys/kern/mm/pgalloc.h"

extern u32 pm_ide_trial_status;
u32 pm_ide_trial_timing(int drive, int restore, int *rev);

enum { TRY_MAGIC, TRY_RC, TRY_DRIVE, TRY_REV, TRY_PIO, TRY_DMA, TRY_W63, TRY_W88, TRY_W93,
       TRY_TIMING0, TRY_TIMING1, TRY_TIMING2, TRY_CODE, TRY_GOOD, TRY_BAD_LBA, TRY_BAD_OFF,
       TRY_WANT, TRY_GOT, TRY_STATUS, TRY_PIO_US, TRY_DMA_US, TRY_AFTER, TRY_SECTORS,
       TRY_ATA_STATUS, TRY_ATA_ERROR };

static u32 trial_us(void)
{
    u32 lo, hi;
    sys_time_now(&lo, &hi);
    return lo;
}

static int trial_pio(int drive, u32 lba, u32 n, void *dst)
{
    IdeAddr a;
    int rc = ide_addr_make(&drive_geom[drive], drive, lba, &a);
    return rc ? rc : ide_pio_command(drive, &a, n, dst, 0);
}

static int trial_dma(int drive, u32 lba, u32 n, void *dst)
{
    IdeAddr a;
    int rc = ide_addr_make(&drive_geom[drive], drive, lba, &a);
    return rc ? rc : ide_dma_read(drive, &a, n, dst);
}

/* op: 0 = look only, 1 = multiword DMA, 2 = Ultra DMA up to mode 2, 3 = best mode. */
int ide_dma_trial(u32 op, u32 out[128])
{
    static const u8 sizes[] = {1, 2, 127, 128};
    u16 id[IDE_IDENTIFY_WORDS];
    int drive = 0, rev;
    memset(out, 0, 512);
    out[TRY_MAGIC] = 0x444d4131;
    while (drive < IDE_MAX_DRIVES &&
           !(drive_present[drive] && ide_bus_mode_max(drive, IDE_XFER_MWDMA) >= 0 && drive_mode[drive].dma)) drive++;
    out[TRY_DRIVE] = drive;
    if (drive == IDE_MAX_DRIVES || op > 3) return out[TRY_RC] = IDE_ERR_NO_DRIVE, 0;
    out[TRY_TIMING0] = pm_ide_trial_timing(drive, 0, &rev);
    out[TRY_REV] = rev;
    out[TRY_PIO] = drive_mode[drive].pio;
    out[TRY_DMA] = drive_mode[drive].dma;
    out[TRY_SECTORS] = drive_info[drive].total_sectors;
    int rc = ide_identify_data(drive, id);
    if (!rc) rc = ide_pio_finish(IDE_PROBE_BSY_MS);
    out[TRY_W63] = id[63]; out[TRY_W88] = id[88]; out[TRY_W93] = id[93];
    if (rc || !op) return out[TRY_RC] = rc, 0;

    u8 code = drive_mode[drive].dma;
    if (op == 1) code = ide_mode_pick(drive, IDE_XFER_MWDMA, id[63] & 7, 0x20);
    else if (!(code & 0x40)) code = 0;
    else if (op == 2 && code > 0x42) code = ide_mode_pick(drive, IDE_XFER_UDMA, id[88] & 7, 0x40);
    u32 pfn;
    if (!code || !pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, 32, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                                        pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &pfn))
        return out[TRY_RC] = IDE_ERR_NO_DRIVE, 0;
    u8 *want = P2V(pfn * PAGE_SIZE), *got = want + 65536;
    ide_select_drive(drive);
    rc = ide_wait_bsy(IDE_IO_TIMEOUT_MS);
    if (!rc) ide_mode_apply(drive, code & 0x40 ? IDE_XFER_UDMA : IDE_XFER_MWDMA, &code);
    out[TRY_CODE] = code;
    if (!code) rc = IDE_ERR_IO;
    out[TRY_TIMING1] = pm_ide_trial_timing(drive, 0, &rev);

    u32 step = out[TRY_SECTORS] / 64;
    for (u32 i = 0; !rc && i < 64; i++) {
        u32 lba = i * step, n = sizes[i & 3];
        rc = trial_pio(drive, lba, n, want);
        if (rc) break;
        memset(got, 0xa5, 65536);
        out[TRY_BAD_LBA] = lba;
        rc = trial_dma(drive, lba, n, got);
        out[TRY_STATUS] = pm_ide_trial_status;
        out[TRY_ATA_STATUS] = ide_bus_alt();
        out[TRY_ATA_ERROR] = ide_bus_in(IDE_REG_ERROR);      /* bit 7 = CRC */
        for (u32 k = 0; !rc && k < n * 512; k += 4)
            if (*(u32 *)(want + k) != *(u32 *)(got + k)) {
                out[TRY_BAD_OFF] = k;
                out[TRY_WANT] = *(u32 *)(want + k);
                out[TRY_GOT] = *(u32 *)(got + k);
                rc = -100;
            }
        if (!rc) out[TRY_GOOD]++;
    }
    if (!rc) {
        u32 t = trial_us();                              /* 1 MiB and 8 MiB in a row */
        for (u32 i = 0; !rc && i < 16; i++) rc = trial_pio(drive, i * 128, 128, want);
        out[TRY_PIO_US] = trial_us() - t;
        t = trial_us();
        for (u32 i = 0; !rc && i < 128; i++) rc = trial_dma(drive, 65536 + i * 128, 128, got);
        out[TRY_DMA_US] = trial_us() - t;
    }
    out[TRY_TIMING2] = pm_ide_trial_timing(drive, 1, &rev);
    out[TRY_AFTER] = trial_pio(drive, 0, 1, want);
    pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, pfn, 32);
    out[TRY_RC] = rc;
    return 0;
}
