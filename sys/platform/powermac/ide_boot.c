#include "ide_boot.h"
#include "install_backend.h"
#include "ide_contract.h"
#include "sys/dev/ata/atapi_body.h"
#include "dev.h"
#include "apm.h"
#include "sys/fs/ext2/ext2.h"

u32 pm_ide_base[PM_IDE_BANKS];
void pm_ide_boot(void)
{
    ide_detect_devices();
    pm_format_register();
}

/* root がどれでも同じ。cd0 を先に取る netcd の後に呼ぶ。 */
void pm_cd_boot(void)
{
    AtapiModuleApi cd;
    if (pm_cd_bank >= 0 && pm_ide_base[pm_cd_bank] &&
        !atapi_module_init(&cd) && cd.device)
        dev_register_cd(cd.device, -1);
}

int pm_root_select(void)
{
    IdeInfo info;
    if (!pm_partition_name(pm_root_unit) || dev_block_ioctl(dev_raw_disk(pm_root_unit), DEV_BLOCK_INFO, &info) || info.phys_sector_size != 512)
        return EXT2_ERR_IO;
    return pm_partition_register(pm_root_unit, info.total_sectors, pm_root_partition);
}
