/* Publish /host without waiting for a connected host. */
#include "hostfs.h"
#include "sys/fs/serialfs/serialfs.h"
#include "kprintf.h"
#include "config.h"
#include "sys/kern/init/sysconfig.h"
#include "sys/dev/block/netcd.h"
#if KBOOT_LINK
#include "sys/kern/idle_work.h"
#endif

int pm_hostfs_boot(u32 tb_hz, int rc, int enabled)
{
    if (!rc && !enabled) return 0;
    struct SfsPersistentConfig cfg = {
        .lan_enabled = 1,
#if KBOOT_LINK
        .io = &sfs_link_io, .describe = sfs_link_describe,
        .bulk = &sfs_bulk_ops,
#else
        .io = &pm_hostfs_io, .io_ctx = &pm_hostfs_transport,
#endif
    };
#if KBOOT_LINK
    (void)tb_hz;
    if (!rc) rc = idle_work_register(sfs_link_poll);
#else
    if (!rc) rc = pm_hfs_set_clock(tb_hz);
#endif
    if (!rc) rc = serialfs_init();
    if (!rc) rc = sfs_persistent_start(&cfg);
    if (rc) kprintf(0x07, "HOSTFS init rc=%d\r\n", rc);
#if KBOOT_LINK
    if (!rc) {
        char alias[64];
        if (sysconfig_get_str(SYS_NETCD_CFG, "NETCD", alias, sizeof(alias)) > 0)
            kprintf(0x07, "[netcd] register rc=%d\n", netcd_register(alias));
    }
#endif
    return rc;
}
