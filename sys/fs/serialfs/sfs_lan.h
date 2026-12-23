#ifndef FS_SFS_LAN_H
#define FS_SFS_LAN_H

#include "sfs_client.h"
#include "net_eth.h"

#define SFS_LAN_ETHERTYPE OS32_ETHERTYPE
#define SFS_LAN_MAC_LEN ETH_ALEN
#define SFS_LAN_HDR_LEN ETH_HLEN
#define SFS_LAN_MIN_FRAME ETH_ZLEN
#define SFS_LAN_MAX_FRAME (SFS_LAN_HDR_LEN + SFS_BUFFER_FRAME)
#define SFS_LAN_RX_CAP 1536
#define SFS_LAN_RX_BUDGET 8
#define SFS_LAN_PUT_MS 1000
#define SFS_LAN_BAUD 115200

#endif
