/* One image stream shared with /host. LAN_STREAM_DESIGN §4. */
#include "netcd.h"
#include "sys/fs/serialfs/serialfs.h"
#include "sys/net/link.h"
#include "sys/net/bulk_wire.h"
#include "sys/kern/kstring.h"
#include "os32_kapi_shared.h"

#define NETCD_IDLE_TICKS 3000u

struct NetCdContext {
    struct link_xs_info image;
    u32 media_gen, last_use, session;
    char alias[64];
    u16 alias_len;
    int identified, recheck;
};

static struct NetCdContext cd;
static int registered;

static int netcd_write(Device *dev, int lba, int count, const void *buf)
{
    (void)dev; (void)lba; (void)count; (void)buf;
    return OS32_ERR_ROFS;
}

static Device cd_device = {
    .name = "cd0", .type = DEV_BLOCK, .bus_type = DEV_BUS_NONE,
    .sect_size = SFS_LOGICAL_BLOCK_SIZE, .blk_write = netcd_write,
    .priv = &cd, .blk_read_u32 = netcd_read, .media_check = netcd_media_check
};

static int netcd_adopt(Device *dev, const struct link_xs_info *info)
{
    struct NetCdContext *ctx = dev->priv;
    if ((info->size_lo & 511) || info->size_hi >= 512) {
        ctx->recheck = 1;
        return OS32_ERR_IO;
    }
    const struct link_xs_info *old = &ctx->image;
    int changed = ctx->identified &&
        (old->size_lo != info->size_lo || old->size_hi != info->size_hi ||
         old->mtime_lo != info->mtime_lo || old->mtime_hi != info->mtime_hi);
    ctx->image = *info;
    ctx->session = link_xs_session();
    ctx->identified = 1;
    ctx->recheck = 0;
    dev->total_sects = (info->size_lo >> 9) | (info->size_hi << 23);
    if (changed) ctx->media_gen++;
    return changed ? OS32_ERR_STALE : 0;
}

static int netcd_fetch(Device *dev, u32 lba, void *buf, u32 bytes, int reopen)
{
    struct NetCdContext *ctx = dev->priv;
    struct link_xs_info info;
    int n = sfs_stream_read(XS_IMAGE_R, ctx->alias, ctx->alias_len, lba, buf, bytes,
                            reopen, &info);
    if (n < 0) {
        ctx->recheck = 1;
        return n;
    }
    if (info.opened) {
        int rc = netcd_adopt(dev, &info);
        if (rc) return rc;
    }
    return (u32)n == bytes ? 0 : OS32_ERR_IO;
}

int netcd_media_check(Device *dev, u32 *generation)
{
    if (!dev || !dev->priv || !generation) return OS32_ERR_INVAL;
    struct NetCdContext *ctx = dev->priv;
    const SfsClient *client = sfs_persistent_client();
    if (!client) return OS32_ERR_HOSTDOWN;
    int rc = 0;
    if (!ctx->identified || ctx->recheck || ctx->session != link_xs_session() ||
        (u32)(client->io->now(client->ctx) - ctx->last_use) >= NETCD_IDLE_TICKS)
        rc = netcd_fetch(dev, 0, 0, 0, 1);
    *generation = ctx->media_gen;
    if (!rc) ctx->last_use = client->io->now(client->ctx);
    return rc;
}

int netcd_read(Device *dev, u32 lba, int count, void *buf)
{
    if (!dev || !dev->priv || !buf || count <= 0 || (u32)count > (0x7fffffffu >> 9))
        return OS32_ERR_INVAL;
    struct NetCdContext *ctx = dev->priv;
    if (!ctx->identified) {
        u32 generation;
        int rc = netcd_media_check(dev, &generation);
        if (rc) return rc;
    }
    if (lba > dev->total_sects || (u32)count > dev->total_sects - lba)
        return OS32_ERR_INVAL;
    const SfsClient *client = sfs_persistent_client();
    if (!client) return OS32_ERR_HOSTDOWN;
    int rc = netcd_fetch(dev, lba, buf, (u32)count << 9, ctx->recheck);
    if (!rc) ctx->last_use = client->io->now(client->ctx);
    return rc;
}

int netcd_register(const char *alias)
{
    if (!alias) return OS32_ERR_INVAL;
    u32 len = kstrlen(alias);
    if (!len || len >= sizeof(cd.alias))
        return OS32_ERR_INVAL;
    if (registered || dev_find(cd_device.name)) return OS32_ERR_EXIST;
    /* Boot wiring calls this only in stage I. No host contact at registration. */
    /* The general cdN helper is supplied in I; cd0 is mandatory here. With
     * a valid static Device and no duplicate, registration can only be full. */
    if (dev_register(&cd_device)) return OS32_ERR_FULL;
    kstrncpy(cd.alias, alias, sizeof(cd.alias));
    cd.alias_len = (u16)len;
    cd.media_gen = 1;
    registered = 1;
    return 0;
}
