#include "ide_boot.h"
#include "ext2_medium_contract.h"
#include "ide_contract.h"
#include "sys/dev/ata/atapi_module.h"
#include "arch_io.h"
#include "kboot_info.h"
#include "kernel_boot.h"
#include "dev.h"

u32 pm_ide_base[PM_IDE_BANKS];

/* Module import slots carry functions only. */
u32 pm_ide_window(int bank) { return pm_ide_base[bank]; }
int pm_atapi_bank(void) { return pm_cd_bank; }
int pm_atapi_target(void) { return pm_cd_target; }
void pm_atapi_delay(u32 us)
{
    u32 start = ppc_read_tb();
    u32 ticks = (ppc_boot_info()->tb_hz / 1000000u + 1u) * us;
    while (ppc_read_tb() - start < ticks) {}
}

void pm_ide_boot(void)
{
    ide_detect_devices();
    for (int d = 0; d < IDE_MAX_DRIVES; ++d)
        if (ide_drive_present(d)) dev_register_hdd(d);
    ext2_medium_register(EXT2_MEDIUM_HD, &ext2_medium_ide_ops);
}

/* root がどれでも同じ。cd0 を先に取る netcd の後に呼ぶ。 */
void pm_cd_boot(void)
{
    if (pm_cd_bank >= 0 && pm_ide_base[pm_cd_bank])
        (void)atapi_module_load();
}
