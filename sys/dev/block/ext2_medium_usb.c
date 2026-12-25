#include "../../fs/ext2/ext2.h"
#include "dev.h"
#include "ext2_medium_contract.h"
#include "os32_kapi_shared.h"

static int usb_claims(int drv)
{
    return drv == OS32_DRV_USB(0) || drv == OS32_DRV_USB(1);
}

static Device *usb_dev(int drv)
{
    return dev_find(drv == OS32_DRV_USB(0) ? "ud0" : "ud1");
}

static int usb_part(int drv, u32 *start, u32 *len, int *later)
{
    Device *d = usb_dev(drv);
    u32 gen;
    if (!d || !d->media_check || d->media_check(d, &gen)) return EXT2_ERR_IO;
    if (d->sect_size != 512) return EXT2_ERR_INVAL;
    if (later) *later = 0;
    *start = 0;
    *len = d->total_sects;
    return EXT2_OK;
}

static int usb_total(int drv, u32 *len)
{
    u32 start;
    return usb_part(drv, &start, len, NULL);
}

static int usb_present(int drv)
{
    u32 len;
    return usb_total(drv, &len) == EXT2_OK;
}

static int usb_range(int drv, u32 lba, u32 count)
{
    Device *d = usb_dev(drv);
    return d && !lba && count <= d->total_sects;
}

const struct ext2_medium_ops ext2_medium_usb_ops = {
    .claims = usb_claims, .dev = usb_dev, .find_part = usb_part,
    .total_sectors = usb_total, .present = usb_present, .range_ok = usb_range,
};
