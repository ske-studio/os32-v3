#ifndef PLATFORM_DEVICE_H
#define PLATFORM_DEVICE_H

#include "types.h"

/* Fixed synchronous device calls. State and fd ownership stay in loop_dev. */
int platform_loop_dev_get_geometry(int slot, u16 *c, u8 *h, u8 *s,
                                   u16 *bps, u32 *total);
int platform_loop_dev_read_chs(int slot, u16 c, u8 h, u8 s, void *buf);
int platform_loop_dev_read_lba(int slot, u32 lba, u32 count, void *buf);
int platform_loop_dev_attach(const char *path, int slot);
struct OS32_LoopCdMap;
int platform_loop_dev_attach_cd(const char *path, int slot, const struct OS32_LoopCdMap *map);
void platform_loop_dev_detach(int slot);
int platform_loop_dev_status(int slot, u32 *total, int *bps);

/* IDE state stays in the driver; KAPI range/authorization checks stay above. */
void platform_ide_init(void);
int platform_ide_drive_present(int drv);
int platform_ide_identify(int drv, void *info);
int platform_ide_read_sector(int drv, u32 lba, void *buf);
int platform_ide_write_sector(int drv, u32 lba, const void *buf);
int platform_ide_write_sectors(int drv, u32 lba, u32 cnt, const void *buf);
int platform_ide_flush(int drv);
int platform_ide_get_info(int drv, void *info);

/* Value-only FS geometry; partition arithmetic remains in the caller. */
struct platform_disk_geometry {
    u32 total_sectors;
    u16 cylinders, heads, sectors, phys_sector_size;
};

/* FS owns format registration and serialfs session state. */
struct _Device;
int platform_block_busy(struct _Device *dev, u32 lba, u32 count);
struct fat_part {
    u32 start, sectors;
    u16 heads, spt;
    u8 fat32;
};
/* number 0 selects the first OS32 partition. Failure leaves start and len unchanged. */
int platform_part_resolve(int unit, unsigned number, int formatting,
                          u32 *start, u32 *len, int *later);
int platform_fat_part(int unit, unsigned number, int formatting, struct fat_part *out);
int platform_fat_format(int drv);
int platform_ext2_format(int drv, u32 sectors);
int platform_ext2_format_at(int drv, u32 start_lba, u32 length);
int platform_serialfs_session_begin(void);
int platform_serialfs_session_end(int exit_code);

/* PCI owns enumeration/config/bind state; D3 owns BAR resources. */
struct pci_bind_info;
int platform_pci_count(void);
int platform_pci_get(u32 idx, void *out);
u32 platform_pci_cfg_read32(u32 bus, u32 dev, u32 fn, u32 reg);
int platform_pci_bind_info_get(int idx, struct pci_bind_info *out);

/* NP2 detection and information keep the driver's absent-device behavior. */
int platform_np2_detect(void);
int platform_np2_get_version(char *buf, int maxlen);

/* Legacy KCG controls stay in the resident facade, independent of ROM loading. */
void platform_kcg_init(void);
void platform_kcg_set_scale(int scale);
int platform_kcg_load_font(const char *path);

#endif /* PLATFORM_DEVICE_H */
