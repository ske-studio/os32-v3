/* Publish /host without waiting for a connected host. */
#include "hostfs.h"
#include "sys/fs/serialfs/serialfs.h"
#include "kprintf.h"
#include "config.h"
#include "sys/kern/init/sysconfig.h"
#include "sys/dev/block/netcd.h"
#include "sys/kern/idle_work.h"

int pm_hostfs_boot(u32 tb_hz, int rc, int enabled)
{
    if (!rc && !enabled) return 0;
    struct SfsPersistentConfig cfg = {
        .lan_enabled = 1,
        .io = &sfs_link_io, .describe = sfs_link_describe,
        .bulk = &sfs_bulk_ops,
    };
    (void)tb_hz;
    if (!rc) rc = idle_work_register(sfs_link_poll);
    if (!rc) rc = serialfs_init();
    if (!rc) rc = sfs_persistent_start(&cfg);
    if (rc) kprintf(KLOG_ATTR, "[hostfs] init rc=%d\n", rc);
    if (!rc) {
        char alias[64];
        if (sysconfig_get_str(SYS_NETCD_CFG, "NETCD", alias, sizeof(alias)) > 0)
            kprintf(KLOG_ATTR, "[netcd] register rc=%d\n", netcd_register(alias));
    }
    return rc;
}
