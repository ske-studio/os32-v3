#include "boot_root.h"
#include "sys/kern/dev/ram_ro.h"
#include "sys/fs/vfs.h"
#include "sys/fs/isofs/iso9660.h"
#include "sys/fs/ramfs/ramfs.h"

#include "crc32.h"
#include "endian_le.h"
#include "lz4.h"
#include "pgalloc.h"
#include "memmap.h"

int boot_root_unpack(const u8 *record, const u8 *data, u32 frame_bytes,
                     struct boot_root_image *image)
{
    u32 packed = le32_rd(record + 8);
    u32 length = le32_rd(record + 12);
    u32 pfn;
    *image = (struct boot_root_image){0};
    if (!packed || packed > frame_bytes || !length || length > 0x7fffffff)
        return -1;
    u32 pages = (length + PAGE_SIZE - 1) / PAGE_SIZE;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, pages, MEM_POOL_BASE / PAGE_SIZE,
                               pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &pfn))
        return -2;
    u8 *dst = P2V(pfn * PAGE_SIZE);
    int rc = -3;
    if (lz4_decode(data, packed, dst, length) == (int)length) {
        if (crc32_calc(dst, length) == le32_rd(record + 4)) {
            *image = (struct boot_root_image){dst, length};
            return 0;
        }
        rc = -4;
    }
    pgalloc_free_n_owner(LEDGER_OWNER_BOOT, pfn, pages);
    return rc;
}

int boot_root_fs_init(void)
{
    return vfs_register_fs(&iso9660_ops);
}

int boot_root_start(const struct boot_root_image *image)
{
    static struct ram_ro root;
    int rc = ram_ro_register(&root, image);
    if (rc) return rc;
    rc = vfs_mount("/", "rd0", "iso9660");
    if (rc) return rc;
    rc = vfs_register_fs(&ramfs_ops);
    if (rc) return rc;
    return vfs_mount("/tmp", "rd1", "ramfs");
}
