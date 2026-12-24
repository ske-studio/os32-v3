#include "boot_usr.h"
#include "config.h"
#include "vfs.h"
#include "kprintf.h"
#include "kstring.h"
#include "sysconfig.h"
#include "usr_mount.h"

static int usr_rule(const char *prefix, int root, const char *dev)
{
    char path[VFS_MAX_PATH], value[VFS_MAX_DEVNAME];
    if (root + sizeof(SYS_SYSTEM_CFG) > sizeof(path)) return VFS_ERR_NAMETOOLONG;
    kmemcpy(path, prefix, root);
    kmemcpy(path + root, SYS_SYSTEM_CFG, sizeof(SYS_SYSTEM_CFG));
    int rc = bootcfg_get_path(path, "USRDEV", value, sizeof(value));
    if (rc < 0) return VFS_ERR_IO;
    return *value && !kstrcmp(value, dev);
}

void boot_usr_mount(void)
{
    char dev[VFS_MAX_DEVNAME], skip[2];
    vfs_set_usr_rule(usr_rule);
    int rc = bootcfg_get("USRDEV", dev, sizeof(dev));
    if (rc < 0 || (*dev && bootcfg_get("USRSKIP", skip, sizeof(skip)) < 0)) {
        kprintf(KLOG_ATTR, "[usr] " SYS_CFG_ERROR, SYS_SYSTEM_CFG);
        return;
    }
    if (!*dev || *skip == '1') return;
    rc = usr_attach(dev, vfs_devname, vfs_umount_checked, vfs_mount);
    if (rc) kprintf(KLOG_ATTR, "[usr] %s: mount failed rc=%d\n", dev, rc);
    else kprintf(KLOG_ATTR, "[usr] %s mounted\n", dev);
}

int boot_usr_missing(void)
{
    char dev[VFS_MAX_DEVNAME];
    return bootcfg_get("USRDEV", dev, sizeof(dev)) == 1 && *dev &&
           kstrcmp(dev, vfs_devname("/usr"));
}
