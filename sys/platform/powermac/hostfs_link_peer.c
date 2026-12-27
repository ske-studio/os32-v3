#include "hostfs.h"

static u8 allowed[6];
static int fixed;
void pm_hfs_bind_peer(const u8 mac[6])
{
    fixed = 0;
    for (u32 i = 0; i < 6; ++i) {
        allowed[i] = mac[i];
        if (mac[i] != 255) fixed = 1;
    }
}
const u8 *pm_hfs_link_allowed_peer(void) { return fixed ? allowed : 0; }
