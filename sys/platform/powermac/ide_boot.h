#pragma once
#include "types.h"
#define PM_IDE_VA 0xfe3c7000U
#define PM_IDE_CTL 0x160U
#define PM_IDE_BANKS 2
struct pm_ide_dma_boot { u32 dbdma_pa; u8 rev; };
extern struct pm_ide_dma_boot pm_ide_dma_boot[PM_IDE_BANKS];
void pm_ide_dma_init(void);
extern u32 pm_ide_base[PM_IDE_BANKS];
u32 pm_ide_pci_phys(int device, u32 address, u32 bytes);
void pm_ide_capture(u32 pa[PM_IDE_BANKS]);
#if OS32_FEATURE_IDE
extern int pm_root_unit;
extern int pm_cd_bank;
u32 pm_ide_window(int bank);
int pm_atapi_bank(void);
void pm_ide_boot(void);
void pm_cd_boot(void);
#else
static inline void pm_ide_boot(void) {}
static inline void pm_cd_boot(void) {}
#endif
