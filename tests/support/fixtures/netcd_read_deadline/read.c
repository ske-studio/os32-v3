#include "sys/dev/block/netcd.h"
#include "sys/fs/serialfs/serialfs.h"
#include "sys/net/link.h"
#include "sys/net/bulk_wire.h"
#include "sys/kern/kstring.h"
#include "os32_kapi_shared.h"

enum { SECTORS = 2048 };
static u8 medium[SECTORS * SFS_LOGICAL_BLOCK_SIZE];
static u8 result[sizeof(medium)];
static u32 ticks;
static Device *device;

static u32 now(void *ctx) { return ticks; }
static const SfsIo io = { .now = now };
static const SfsClient client = { .io = &io, .sid = 1 };

static u32 session, opens, calls, next, stamp;
static int active, short_read;
const SfsClient *sfs_persistent_client(void) { return &client; }
u32 link_xs_session(void) { return session; }
Device *dev_find(const char *name) { return device; }
int dev_register(Device *dev)
{
    device = dev;
    return 0;
}

int sfs_stream_read(u8 kind, const char *alias, u16 len, u32 pos, void *out, u32 bytes,
                    int reopen, struct link_xs_info *info)
{
    if (kind != XS_IMAGE_R || len != 7 || kstrncmp(alias, "install", len)) return OS32_ERR_IO;
    calls++;
    int opened = !active || reopen || pos != next;
    opens += opened;
    active = 1;
    *info = (struct link_xs_info){ .opened = opened, .size_lo = sizeof(medium), .mtime_hi = stamp };
    next = pos + bytes / 512;
    if (bytes) kmemcpy(out, medium + pos * 512, bytes);
    ticks += 120;
    return short_read ? bytes - 512 : bytes;
}

int main(void)
{
    u32 gen;
    for (u32 i = 0; i < sizeof(medium); ++i) medium[i] = (u8)(i + i / 512);
    if (netcd_register("install") || calls) return 1;
    for (int i = 0; i < SECTORS; i += 128) {
        if (netcd_media_check(device, &gen) || gen != 1 || calls != 1 + i / 128) return 2;
        if (netcd_read(device, i, 128, result + i * 512)) return 3;
    }
    if (opens != 1 || memcmp(result, medium, sizeof(result))) return 4;
    session++;
    if (netcd_media_check(device, &gen) || opens != 2) return 5;
    ticks += 3000;
    if (netcd_media_check(device, &gen) || opens != 3) return 6;
    short_read = 1;
    if (netcd_read(device, 0, 2, result) != OS32_ERR_IO) return 7;
    short_read = 0;
    active = 0; /* /host took the stream. */
    stamp++;
    if (netcd_read(device, 2, 2, result) != OS32_ERR_STALE) return 8;
    if (netcd_media_check(device, &gen) || gen != 2) return 9;
    return 0;
}
