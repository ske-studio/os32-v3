#ifndef OS32_PPC_MEMMAP_H
#define OS32_PPC_MEMMAP_H
#include "ppc_oea.h"
#include "platform_of_layout.h"
#define PM_SND_REG_VA 0xFE3C9000U
#define PM_SND_ODMA_VA 0xFE3CA000U
#define PM_RAGE_REG_VA 0xFE3CB000U
#define PM_RAGE_CURSOR_VA 0xFE3CF000U
#define PM_RAGE_WINDOW_VA 0xFE800000U
#define PM_RAGE_REG_PAGES 4U
#define PM_SND_POOL_BASE MEM_DMA_POOL_BASE
#define PM_SND_PAGES 5U
/* USB uses the upper half of the permanent DMA reservation. GEM follows it in boot-owned RAM. */
#define PM_USB_POOL_BASE (MEM_DMA_POOL_END + 1 - PM_USB_DMA_BYTES)
#define PM_GEM_POOL_BASE (MEM_DMA_POOL_END + 1)
#define PM_GEM_POOL_END(bytes) (PM_GEM_POOL_BASE + (bytes))

/* Only reserved RAM below PM_BAT_RAM_END is identity mapped. */
static inline void *pm_p2v_ram(u32 pa) { return (void *)pa; }
static inline u32 pm_v2p_ram(const void *p) { return (u32)p; }
static inline u32 pm_p2v_io(u32 pa) { return PM_IO_ALIAS+(pa & ~PPC_PAGE_MASK); }
#endif
