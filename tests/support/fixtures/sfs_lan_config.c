/* 期待の出所: serialfs_persistent.md §sfs_lan_config。設定ファイルの読取りだけを代替。 */
#include "fail.h"
#include "sys/fs/serialfs/serialfs.h"
#include "sysconfig.h"
#include "config.h"
#include "kstring.h"
#include "os32_kapi_shared.h"

static int netcd = -1, system_lan = -1;
static const char *net_peer = "", *system_peer = "";

int sysconfig_get_int(const char *path, const char *key, int def)
{
    FAIL_IF(kstrcmp(key, "SFS_LAN"), "lan-key");
    int value = kstrcmp(path, SYS_NETCD_CFG) ? system_lan : netcd;
    return value < 0 ? def : value;
}

int sysconfig_get_str(const char *path, const char *key, char *out, int cap)
{
    FAIL_IF(kstrcmp(key, "SFS_LAN_PEER"), "peer-key");
    FAIL_IF(kstrcmp(path, SYS_NETCD_CFG) && kstrcmp(path, SYS_SYSTEM_CFG), "path");
    const char *peer = kstrcmp(path, SYS_NETCD_CFG) ? system_peer : net_peer;
    kstrncpy(out, peer, cap);
    return kstrlen(out);
}

int main(void)
{
    struct sfs_lan_config lan;
    FAIL_IF(sfs_lan_config_read(0, &lan) || lan.enabled || lan.fixed, "pc98-default");
    FAIL_IF(sfs_lan_config_read(1, &lan) || !lan.enabled || lan.fixed, "pm-default");
    system_lan = 0;
    FAIL_IF(sfs_lan_config_read(1, &lan) || lan.enabled || lan.fixed, "off");
    system_lan = 1;
    netcd = 0;
    system_peer = "02:aB:00:0F:fe:19";
    const u8 expected[] = {2, 0xab, 0, 15, 0xfe, 0x19};
    FAIL_IF(sfs_lan_config_read(0, &lan) || !lan.enabled || !lan.fixed ||
            memcmp(lan.peer, expected, 6), "system-peer");
    netcd = 1;
    FAIL_IF(sfs_lan_config_read(0, &lan) || !lan.enabled || lan.fixed, "netcd-first");
    net_peer = "02:00:00:00:00:xy";
    FAIL_IF(sfs_lan_config_read(1, &lan) != OS32_ERR_INVAL, "invalid");
    netcd = system_lan = 0;
    net_peer = "02:00:00:00:00:42";
    FAIL_IF(sfs_lan_config_read(0, &lan) || lan.enabled || !lan.fixed ||
            lan.peer[5] != 0x42, "off-peer");
    return 0;
}
