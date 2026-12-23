/* Exercise the real CD provider with two synthetic discs. */
#include "sys/dev/ata/atapi.h"
#include "sys/dev/ata/atapi_body.h"
#include "isofs/iso9660.h"
#include "isofs/iso9660_media.h"
#include "endian_le.h"
#include "kstring.h"

extern int wrap_dev_blk_read(const char *name, u32 lba, int count, void *buf);
int ring3_user_ranges_writable(u32 p, u32 size, u32 other, u32 other_size)
{
    return p && size == ISO_SECTOR_SIZE && !other && !other_size;
}
void ring3_fault_kill(void) { __builtin_trap(); }

static u32 volume = 32, generation, last_lba, last_count;
static int pvd_changes, directory_changes, file_changes, transfers, pvds, error;
static int notices, media_status;
static u8 content;

static int check_generation(Device *dev, u32 *gen)
{
    *gen = generation;
    return media_status;
}

int atapi_init(void) { return 1; }
int atapi_drive_index(void) { return 0; }
u32 atapi_media_gen(void) { return generation; }
int atapi_read_capacity(AtapiCapacity *cap)
{
    cap->sector_size = ISO_SECTOR_SIZE;
    cap->total_sectors = volume;
    return 0;
}

int atapi_read_sectors(u32 lba, u32 count, void *out)
{
    u8 *p = out;
    transfers++;
    last_lba = lba;
    last_count = count;
    if (error) return error;
    if (count != 1) return VFS_ERR_IO;
    kmemset(p, 0, ISO_SECTOR_SIZE);
    if (lba == ISO_PVD_LBA) {
        pvds++;
        p[0] = ISO_PVD_TYPE_PRIMARY;
        kmemcpy(p + 1, ISO_PVD_MAGIC, 5);
        p[6] = ISO_PVD_VERSION;
        le32_wr(p + ISO_PVD_VOLUME_SIZE, volume);
        le16_wr(p + ISO_PVD_BLOCK_SIZE, ISO_SECTOR_SIZE);
        p += ISO_PVD_ROOT_REC;
        p[0] = ISO_ROOT_REC_LEN;
        le32_wr(p + ISO_DR_EXTENT, volume - 2);
        le32_wr(p + ISO_DR_DATA_LEN, ISO_SECTOR_SIZE);
        p[ISO_DR_FLAGS] = ISO_FLAG_DIRECTORY;
        if (pvd_changes) { pvd_changes--; generation++; volume++; }
    } else if (lba == volume - 2) {
        p[0] = ISO_DR_NAME + 1;
        le32_wr(p + ISO_DR_EXTENT, volume - 1);
        le32_wr(p + ISO_DR_DATA_LEN, 1);
        p[ISO_DR_NAME_LEN] = 1;
        p[ISO_DR_NAME] = 'A';
        if (directory_changes) { directory_changes--; generation++; }
    } else if (lba == volume - 1) {
        p[0] = (u8)(volume + content);
        if (file_changes) { file_changes--; generation++; }
    } else return VFS_ERR_IO;
    return 0;
}

#ifdef ISO_REGRESS
static void change_during_listing(const VfsDirEntry *entry, void *data)
{
    notices++;
    generation++;
}
#endif

int probe_iso_media(void)
{
    AtapiModuleApi cd;
    u8 sector[ISO_SECTOR_SIZE];
    if (atapi_module_init(&cd) || !cd.device || dev_register(cd.device) ||
        vfs_register_fs(&iso9660_ops)) return 32;
    Device *dev = cd.device;
#ifdef ISO_REGRESS
    /* The PVD and root directory fit; only the declared volume is too large. */
    dev->total_sects = volume - 1;
    dev->capacity_unverified = 0;
    pvds = 0;
    if (vfs_mount("/disc", "cd0", "iso9660") != VFS_ERR_IO || pvds != 1) return 41;
    dev->total_sects = volume;
    dev->capacity_unverified = 1;
    error = OS32_ERR_HOSTDOWN;
    dev->sect_size = 512;
    transfers = 0;
    if (iso_read_device(dev, U32_MAX / 4, 2, sector) != VFS_ERR_IO ||
        iso_read_device(dev, U32_MAX / 4 + 1, 1, sector) != VFS_ERR_IO ||
        iso_read_device(dev, 0, S32_MAX / 4 + 1, sector) != VFS_ERR_IO ||
        transfers) return 34;
    if (iso_read_device(dev, 16, 2, sector) != error ||
        last_lba != 64 || last_count != 8) return 34;
    dev->capacity_unverified = 0;
    transfers = 0;
    if (iso_read_device(dev, 7, 2, sector) != VFS_ERR_IO || transfers) return 34;
    dev->sect_size = ISO_SECTOR_SIZE;
    error = 0;

    dev->cache_generation_only = 1;
    dev->capacity_unverified = 1;
    dev->media_check = check_generation;
    if (vfs_mount("/disc", "cd0", "iso9660")) return 35;
    generation++;
    directory_changes = 3;
    if (vfs_read("/disc/A", sector, 1) != VFS_ERR_IO ||
        directory_changes != 1) return 39;
    directory_changes = 0;
    file_changes = 3;
    if (vfs_read("/disc/A", sector, 1) != VFS_ERR_IO ||
        file_changes != 1) return 39;
    file_changes = 0;
    if (vfs_ls("/disc", change_during_listing, 0, 0) != VFS_ERR_IO ||
        notices != 1) return 39;
    if (vfs_umount_checked("/disc")) return 35;
#else
    Iso9660Ctx scratch = { .devname = "cd0" };
    int (*convert)(int) = dev->iso_read_error;
    int errors[] = { ATAPI_ERR_NO_MEDIA, OS32_ERR_STALE, OS32_ERR_HOSTDOWN };
    for (unsigned i = 0; i < sizeof(errors)/sizeof(errors[0]); i++) {
        error = errors[i];
        int expected = i ? error : VFS_ERR_IO;
        if (wrap_dev_blk_read("cd0", 16, 1, sector) != error ||
            iso_read_device(dev, 16, 1, sector) != expected ||
            iso9660_resource_refresh(&scratch) != expected) return 33;
        dev->iso_read_error = 0;
        if (iso_read_device(dev, 16, 1, sector) != error ||
            iso9660_resource_refresh(&scratch) != error) return 33;
        dev->iso_read_error = convert;
    }
    error = 0;
    dev->total_sects = volume;
    dev->capacity_unverified = 1;
    if (vfs_mount("/disc", "cd0", "iso9660") || vfs_umount_checked("/disc")) return 35;
    volume = 64;
    for (int cache_only = 1; cache_only >= 0; cache_only--) {
        dev->cache_generation_only = cache_only;
        dev->capacity_unverified = cache_only;
        if (!cache_only) dev->total_sects = 128;
        pvd_changes = 1;
        pvds = 0;
        if (vfs_mount("/disc", "cd0", "iso9660") || pvds != 2) return 36;
        char rel[VFS_MAX_PATH];
        void *raw;
        if (!vfs_route("/disc", rel, sizeof(rel), &raw)) return 36;
        Iso9660Ctx *ctx = raw;
        if (ctx->volume_size != volume || (cache_only && dev->total_sects != 32) ||
            vfs_read("/disc/A", sector, 1) != 1 || sector[0] != volume) return 35;
        int fd = vfs_open("/disc/A", O_RDONLY);
        if (fd < 0) return 37;
        dev->media_check = check_generation;
        media_status = OS32_ERR_HOSTDOWN;
        if (vfs_read_fd(fd, sector, 1) != OS32_ERR_HOSTDOWN ||
            ctx->pc_valid || ctx->ra_valid || ctx->volume_size != volume) return 37;
        media_status = 0;
        if (vfs_read("/disc/A", sector, 1) != 1) return 37;
        content = 1;
        generation++;
        int rc = vfs_read_fd(fd, sector, 1);
        if (cache_only ? (rc != 1 || sector[0] != volume + content || pvds != 2) : rc != VFS_ERR_STALE) return 37;
        content = 0;
        vfs_resource_stale_mount(ctx);
        pvd_changes = 1;
        if (vfs_read("/disc/A", sector, 1) != VFS_ERR_STALE ||
            pvds != 3 || ctx->block_size || ctx->volume_size) return 38;
        if (vfs_read("/disc/A", sector, 1) != 1 || pvds != 4 ||
            ctx->volume_size != volume || sector[0] != volume ||
            vfs_read_fd(fd, sector, 1) != VFS_ERR_STALE) return 38;
        vfs_close(fd);
        if (vfs_umount_checked("/disc")) return 35;
    }
#endif
    return 0;
}
