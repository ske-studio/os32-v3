#include "ide_boot.h"
#include "install_backend.h"
#include "ide_contract.h"
#include "sys/dev/ata/atapi_module.h"
#include "arch_io.h"
#include "kboot_info.h"
#include "kernel_boot.h"
#include "dev.h"
#include "apm.h"
#include "sys/fs/ext2/ext2.h"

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
    pm_format_register();
}

/* root がどれでも同じ。cd0 を先に取る netcd の後に呼ぶ。 */
void pm_cd_boot(void)
{
    if (pm_cd_bank >= 0 && pm_ide_base[pm_cd_bank])
        (void)atapi_module_load();
}

int pm_root_select(void)
{
    IdeInfo info;
    if (!pm_partition_name(pm_root_unit) || dev_block_ioctl(dev_raw_disk(pm_root_unit), DEV_BLOCK_INFO, &info) || info.phys_sector_size != 512)
        return EXT2_ERR_IO;
    return pm_partition_register(pm_root_unit, info.total_sectors, pm_root_partition);
}
