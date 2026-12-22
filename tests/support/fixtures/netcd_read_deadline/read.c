#include "sys/dev/block/netcd.h"
#include "sys/fs/serialfs/serialfs.h"
#include "sys/net/host_mailbox.h"
#include "sys/kern/kstring.h"
#include "os32_kapi_shared.h"

enum { SECTORS = 128, ROUND_TRIP = 40 };
static u8 medium[SECTORS * SFS_LOGICAL_BLOCK_SIZE];
static u8 result[sizeof(medium)];
static u32 ticks;
static Device *device;

static u32 now(void *ctx) { return ticks; }
static const SfsIo io = { .now = now };
static const SfsClient client = { .io = &io, .sid = 1 };

const struct SfsBulkOps *sfs_persistent_bulk(void) { return 0; }
const SfsClient *sfs_persistent_client(void) { return &client; }
int sfs_ensure_session(u32 deadline) { return 0; }
void host_alive_snapshot(struct HostAlive *out) { *out = (struct HostAlive){0}; }
Device *dev_find(const char *name) { return device; }
int dev_register(Device *dev)
{
    device = dev;
    return 0;
}

int sfs_bopen(const char *alias, u16 len, struct SfsBlock *out, u32 deadline)
{
    *out = (struct SfsBlock){ .sid = client.sid, .handle = 1, .size = { sizeof(medium) } };
    return 0;
}

int sfs_bclose(const struct SfsBlock *block, u32 deadline) { return 0; }

int sfs_bread(const struct SfsBlock *block, u32 lba, u16 count, void *out, u32 cap, u32 deadline)
{
    u32 bytes = count * SFS_LOGICAL_BLOCK_SIZE;
    ticks += ROUND_TRIP;
    if (ticks >= deadline) return OS32_ERR_TIMEOUT;
    if (lba >= SECTORS || count > SECTORS - lba || bytes > cap)
        return OS32_ERR_INVAL;
    kmemcpy(out, medium + lba * SFS_LOGICAL_BLOCK_SIZE, bytes);
    return 0;
}

int main(void)
{
    for (u32 i = 0; i < sizeof(medium); ++i)
        medium[i] = (u8)(i + i / SFS_LOGICAL_BLOCK_SIZE);
    if (netcd_register("install")) return 1;
    int rc = netcd_read(device, 0, SECTORS, result);
    if (rc == OS32_ERR_TIMEOUT) return 2;
    if (rc || ticks != 64 * ROUND_TRIP) return 1;
    return memcmp(result, medium, sizeof(result)) != 0;
}
