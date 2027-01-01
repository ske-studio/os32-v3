#ifndef PLATFORM_IDE_BUS_H
#define PLATFORM_IDE_BUS_H
#define PLATFORM_IDE_HPA_LIFT 1

#include "io.h"
#include "config.h"
#include "pc98.h"
#include "platform_ide_ports.h"
extern void irq_disable(unsigned int irq);
_Static_assert(IDE_BUS_OPEN8 == PC98_IO_OPEN_BUS8, "ide open bus");
static inline void ide_bus_init(void)        { irq_disable(PC98_IRQ_IDE); }
static inline void ide_bus_select(int bank)  { outp(IDE_BANK1, (unsigned)(bank ? 0x01 : 0x00)); }
static inline u8   ide_bus_in(int reg)       { return (u8)inp(IDE_DATA + 2 * reg); }
static inline void ide_bus_out(int reg, u8 v){ outp(IDE_DATA + 2 * reg, (unsigned)v); }
static inline u8   ide_bus_alt(void)         { return (u8)inp(IDE_ALT_STATUS); }
static inline void ide_bus_ctl(u8 v)         { outp(IDE_DEV_CTRL, (unsigned)v); }
static inline u16  ide_bus_data_word(void)   { return (u16)inpw(IDE_DATA); }

/* PC-98 permits unaligned 16-bit loads and stores. */
typedef u16 ide_unaligned_word __attribute__((aligned(1), may_alias));

/* PIO の手本: FreeBSD sys/dev/ata/ata-lowlevel.c ata_pio_write(),
 * NetBSD sys/dev/ic/wdc.c wdc_dataout_pio()。DRQ の区切りは呼び手が管理し、
 * REP は 1 セクタまで。 */
#define PC98_IDE_WORDS (SYS_HDD_SECTOR_SIZE / sizeof(u16))

static inline void ide_bus_data_read(void *dst, u32 words)
{
    u8 *p = dst;
    while (words) {
        u32 n = words < PC98_IDE_WORDS ? words : PC98_IDE_WORDS;
        pc98_insw(IDE_DATA, p, n);
        p += n * sizeof(u16);
        words -= n;
    }
}

static inline void ide_bus_data_write(const void *src, u32 words)
{
    const u8 *p = src;
    while (words) {
        u32 n = words < PC98_IDE_WORDS ? words : PC98_IDE_WORDS;
        pc98_outsw(IDE_DATA, p, n);
        p += n * sizeof(u16);
        words -= n;
    }
}

static inline int ide_bus_mode_max(int drive, int kind) { return -1; }
static inline void ide_bus_mode_set(int drive, int kind, int mode) {  }
static inline void ide_bus_unit(int drive) {  }
static inline int ide_bus_dma_prepare_in(void *dst, u32 bytes) { return -1; }
static inline void ide_bus_dma_prepare(const void *src, u32 bytes) {  }
static inline void ide_bus_dma_start(void) {  }
static inline int ide_bus_dma_active(void) { return 0; }
static inline int ide_bus_dma_stop(void *dst, u32 bytes) { return -1; }

#endif
