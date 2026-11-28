#ifndef OS32_POWERMAC_PLATFORM_KERNEL_ENTRY_H
#define OS32_POWERMAC_PLATFORM_KERNEL_ENTRY_H
#ifdef __ASSEMBLER__
#define BOOT_FUNCTION(result, name, args, attrs) .extern name
#else
#include "types.h"
#include "ppc_boot.h"
#define BOOT_FUNCTION(result, name, args, attrs) result name args attrs;
#endif

BOOT_FUNCTION(void, ppc_kernel_start, (ppc_ci ci), )

BOOT_FUNCTION(int, pm_verify_entry_pair, (void), )
BOOT_FUNCTION(void, ppc_boot_load_root, (u32 root), )

#undef BOOT_FUNCTION
#endif
