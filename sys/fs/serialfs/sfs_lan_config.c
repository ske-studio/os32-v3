#include "serialfs.h"
#include "net_eth.h"
#include "sysconfig.h"
#include "config.h"
#include "os32_kapi_shared.h"

int sfs_mac_parse(const char *mac, u8 peer[6])
{
    u32 i, j;
    for (i = 0; i < ETH_ALEN; i++) {
        u32 value = 0;
        for (j = 0; j < 2; j++) {
            unsigned char c = (unsigned char)*mac++;
            if (c >= '0' && c <= '9') value = value * 16 + c - '0';
            else if (c >= 'a' && c <= 'f') value = value * 16 + c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') value = value * 16 + c - 'A' + 10;
            else return -1;
        }
        peer[i] = (u8)value;
        if (i + 1 < ETH_ALEN && *mac++ != ':') return -1;
    }
    return *mac ? -1 : 0;
}

int sfs_lan_config_read(int unset, struct sfs_lan_config *out)
{
    const char *path = SYS_NETCD_CFG;
    out->enabled = sysconfig_get_int(path, "SFS_LAN", 0) == 1;
    if (!out->enabled && sysconfig_get_int(SYS_SYSTEM_CFG, "SFS_LAN", unset) == 1) {
        path = SYS_SYSTEM_CFG;
        out->enabled = 1;
    }
    char text[32];
    out->fixed = sysconfig_get_str(path, "SFS_LAN_PEER", text, sizeof(text)) > 0;
    if (out->fixed && sfs_mac_parse(text, out->peer)) return OS32_ERR_INVAL;
    return 0;
}
