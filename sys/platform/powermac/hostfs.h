#ifndef POWERMAC_HOSTFS_H
#define POWERMAC_HOSTFS_H

#include "lan_boot.h"

int pm_hostfs_boot(u32 tb_hz, int rc, int enabled);
void pm_hfs_bind_peer(const u8 peer[6]);
const u8 *pm_hfs_link_allowed_peer(void);

#endif
