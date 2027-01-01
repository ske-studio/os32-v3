/* KeyLargo timing and DBDMA. BSD references in docs/ppc/ata.md. */
#include "ide_bus.h"
#include "platform_ppc_memmap.h"
#include "sys/arch/ppc/kernel_boot.h"
#include "sys/kern/mm/dma_pool.h"
#include "sys/kern/mm/pgalloc.h"
#include "memmap.h"
#include "cpu.h"
#include "endian_dma.h"
#include "kstring.h"
#include "kprintf.h"

enum { TIMING = 0x200, DMA_STATUS = 4, CMDPTR_HI = 8, CMDPTR_LO = 12,
       ACTIVE = 0x400, DEAD = 0x800, FLUSH = 0x2000, CHUNK = 0x8000 };
static volatile u8 *channel[PM_IDE_BANKS], *dma;
static u32 initial[PM_IDE_BANKS], timing[2 * PM_IDE_BANKS];
static struct dma_buf cmds;
static void *bounce;

/* THROWAWAY */
u32 pm_ide_trial_status;
u32 pm_ide_trial_timing(int drive, int restore, int *rev)
{
    *rev = pm_ide_dma_boot[drive / 2].rev;
    if (restore) timing[drive] = initial[drive / 2];
    pm_ide_unit(drive);
    return *rev ? mmio_rd32_le((volatile void *)(pm_ide_base[drive / 2] + TIMING)) : 0;
}

void pm_ide_dma_init(void)
{
    int mapped = 0;
    for (int b = 0; b < PM_IDE_BANKS; b++) {
        struct pm_ide_dma_boot boot = pm_ide_dma_boot[b];
        if (!pm_ide_base[b]) continue;
        if (boot.rev)
            initial[b] = mmio_rd32_le((volatile void *)(pm_ide_base[b] + TIMING));
        timing[2*b] = timing[2*b+1] = initial[b];
        struct ppc_boot_alias a;
        u32 va = PM_IDE_DMA_VA + b * PAGE_SIZE;
        if (boot.dbdma_pa && ppc_boot_alias_plan(boot.dbdma_pa, 0x100, va, &a) &&
            !paging_map_phys(va, a.pa, 1, PAGE_RW | PTE_PCD)) {
            channel[b] = (volatile u8 *)a.va;
            mapped = 1;
        }
        kprintf(KLOG_ATTR, "[ide] bank%d rev=%d dbdma=%08x timing=%08x\n",
                b, boot.rev, boot.dbdma_pa, initial[b]);
    }
    if (!mapped || dma_alloc(PAGE_SIZE, 0, DMA_PHYS_LIMIT, &cmds)) return;
    u32 pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, 16, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &pfn)) {
        dma_free(&cmds);
        return;
    }
    bounce = P2V(pfn * PAGE_SIZE);
}

int pm_ide_mode_max(int drive, int kind)
{
    int b = drive / 2;
    if (!channel[b] || !bounce) return -1;
    if (kind == IDE_XFER_PIO) return b == pm_cd_bank ? -1 : 4;
    if (kind == IDE_XFER_MWDMA) return 2;
    return pm_ide_dma_boot[b].rev == 4 ? 4 : -1;
}

void pm_ide_unit(int drive)
{
    int b = drive / 2;
    dma = channel[b];
    if (pm_ide_base[b] && pm_ide_dma_boot[b].rev)
        mmio_wr32_le((volatile void *)(pm_ide_base[b] + TIMING), timing[drive]);
}

void pm_ide_mode_set(int drive, int kind, int mode)
{
    static const struct { u16 cycle, active; } ns[][5] = {
        [IDE_XFER_PIO] = {{600,180},{390,150},{240,105},{180,90},{120,75}},
        [IDE_XFER_MWDMA] = {{480,240},{165,90},{120,75}},
        [IDE_XFER_UDMA] = {{120,180},{90,150},{60,120},{45,90},{30,90}}
    };
    int fast = pm_ide_dma_boot[drive / 2].rev == 4;
    int tick = fast ? 15 : 30;
    int cycle = (ns[kind][mode].cycle + tick - 1) / tick;
    int act = (ns[kind][mode].active + tick - 1) / tick;
    int rec = cycle - act;
    u32 old = timing[drive], value;
    if (kind == IDE_XFER_PIO) {
        if (!fast) rec = rec > 4 ? rec - 4 : 1;
        value = (old & ~(fast ? 0x3ffu : 0x7ffu)) | (rec << 5) | act;
    } else if (kind == IDE_XFER_MWDMA) {
        if (!fast) rec = rec > 1 ? rec - 1 : 1;
        value = (old & (fast ? 0x3ffu : 0x7ffu)) |
                (rec << (fast ? 15 : 16)) | (act << (fast ? 10 : 11));
    } else {
        value = (old & ~0x1ff00000u) | (cycle << 21) | (act << 25) | 0x100000;
    }
    timing[drive] = value;
    pm_ide_unit(drive);
    kprintf(KLOG_ATTR, "[ide] drive%d %s%d timing=%08x->%08x\n", drive,
            kind == IDE_XFER_PIO ? "pio" : kind == IDE_XFER_UDMA ? "udma" : "mwdma",
            mode, old, value);
}

static void descriptor(u8 *p, u32 command, u32 address)
{
    mmio_wr32_le(p, command);
    mmio_wr32_le(p + 4, address);
    mmio_wr32_le(p + 8, 0);
    mmio_wr32_le(p + 12, 0);
}

int pm_ide_dma_active(void)
{
    return mmio_rd32_le(dma + DMA_STATUS) & ACTIVE;
}

void pm_ide_dma_start(u32 bytes)
{
    u8 *p = cmds.va;
    u32 pa = V2P(bounce);
    arch_dma_flush(bounce, bytes, 0);
    if (bytes > CHUNK) {
        descriptor(p, 0x20000000 | CHUNK, pa);
        bytes -= CHUNK;
        pa += CHUNK;
        p += 16;
    }
    descriptor(p, 0x30000000 | bytes, pa);
    descriptor(p + 16, 0x70000000, 0);
    mmio_wr32_le(dma, 0xfc000000);
    for (u32 n = 0; pm_ide_dma_active() && n < 1000000; n++) {}
    mmio_wr32_le(dma + CMDPTR_HI, 0);
    mmio_wr32_le(dma + CMDPTR_LO, cmds.pa);
    mmio_wr32_le(dma, 0xd8008000);
}

int pm_ide_dma_stop(void *dst, u32 bytes)
{
    u32 status, n = 0;
    mmio_wr32_le(dma, 0xa0002000);
    do {
        status = mmio_rd32_le(dma + DMA_STATUS);
    } while ((status & (ACTIVE | FLUSH)) && ++n < 1000000);
    pm_ide_trial_status = status;
    if (status & (ACTIVE | FLUSH)) return -1;
    if (!dst || (status & DEAD)) return -1;
    memcpy(dst, bounce, bytes);
    return 0;
}
