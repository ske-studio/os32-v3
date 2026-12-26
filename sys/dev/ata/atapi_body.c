#include "atapi_body.h"
#include "os32_kapi_shared.h"
#include "atapi.h"
#include "iso9660.h"
#include "kprintf.h"

static int cd_read(Device *self, int lba, int count, void *buf)
{
    (void)self;
    return atapi_read_sectors((u32)lba, (u32)count, buf);
}

static int cd_media_check(Device *self, u32 *generation)
{
    (void)self;
    *generation = atapi_media_gen();
    return 0;
}

static int cd_iso_read_error(int rc)
{
    if (rc == ATAPI_ERR_NO_MEDIA) return OS32_ERR_NOMEDIUM;
    return rc == OS32_ERR_HOSTDOWN || rc == OS32_ERR_STALE ? rc : VFS_ERR_IO;
}

static int cd_ioctl(Device *self, int cmd, void *arg)
{
    (void)self;
    (void)arg;
    if (cmd != DEV_BLOCK_CD_READY) return -1;
    int rc = atapi_test_unit_ready();
    return rc ? cd_iso_read_error(rc) : 0;
}

static Device cd_device = {
    .name = "cd0", .type = DEV_BLOCK, .bus_type = DEV_BUS_ATAPI,
    .sect_size = ATAPI_SECTOR_SIZE, .blk_read = cd_read, .media_check = cd_media_check,
    .capacity_unverified = 1,
    .ioctl = cd_ioctl, .iso_read_error = cd_iso_read_error
};

int atapi_module_init(AtapiModuleApi *out)
{
    AtapiCapacity cap;
    out->device = 0;
    if (atapi_init() <= 0) {
        kprintf(KLOG_ATTR, "[cd] no ATAPI drive; root retained\n");
        return -1;
    }
    int rc = atapi_read_capacity(&cap);
    /* Keep the driver's spin-up/UA retries. NP21/W's empty tray reports
     * one sector; it cannot contain even the ISO primary descriptor. */
    if (!rc && (cap.total_sectors <= ISO_PVD_LBA || cap.sector_size != ATAPI_SECTOR_SIZE))
        rc = ATAPI_ERR_NO_MEDIA;
    if (rc) {
        kprintf(KLOG_ATTR, "[cd] medium unavailable rc=%d; root retained\n", rc);
    }
    /* The drive survives an empty tray. ATAPI reads do not use this bound;
     * zero only suppresses the boot-time automatic mount. */
    cd_device.total_sects = rc ? 0 : cap.total_sectors;
    cd_device.bus_id = (u8)atapi_drive_index();
    out->device = &cd_device;
    return 0;
}

const struct {
    u32 version;
    int (*initialize)(AtapiModuleApi *);
} atapi_module_ops = {ATAPI_MODULE_OPS_VERSION, atapi_module_init};
