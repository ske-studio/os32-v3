#include "root_boot.h"
#include "bootinfo.h"
#include "endian_le.h"
#include "pgalloc.h"
#include "memmap.h"

extern const u8 __root_record_start[], __root_image_start[];

int pm_root_image(struct boot_root_image *image, u32 frame_bytes)
{
    struct boot_common info = {0};
    int rc = boot_root_unpack(__root_record_start, __root_image_start, frame_bytes, image);
    if (!rc) {
        info.image_valid = 1;
        info.image_crc = le32_rd(__root_record_start + 4);
        info.image_size = image->bytes;
    }
    if (!rc || rc == -3 || rc == -4)
        boot_common_set(&info, BOOTINFO_SRC_NONE);
    return rc;
}

int pm_root_release(const struct boot_root_image *image, int registered,
                    u32 frame_pfn, u32 pages, u32 *before, u32 *after)
{
    if (image->base && !registered &&
        !pgalloc_free_n_owner(LEDGER_OWNER_BOOT, V2P(image->base) / PAGE_SIZE,
                              (image->bytes + PAGE_SIZE - 1) / PAGE_SIZE))
        return -1;
    *before = pgalloc_free_pages();
    if (!pgalloc_free_n_owner(LEDGER_OWNER_BOOT, frame_pfn, pages))
        return -1;
    *after = pgalloc_free_pages();
    return *after - *before == pages ? 0 : -1;
}
