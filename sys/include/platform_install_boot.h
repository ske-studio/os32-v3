/* Machine operations used by the resident shell and installers. */
#ifndef PLATFORM_INSTALL_BOOT_H
#define PLATFORM_INSTALL_BOOT_H

#include "userland/system/inst_hdd.h"

/* Read-only inspection precedes confirmation. Probe and partition consume
 * the same plan whose drive/start/len the caller passes to ext2_format_at. */
/* Probe attempted a media write before failing. Other probe errors precede writes. */
#define HDPREP_E_PROBE (-27)
/* Read the partition length for confirmation. FAT returns 16 or 32. */
int platform_format_info(KernelAPI *api, int unit, unsigned number, unsigned *sectors);
int platform_hdprep_select(KernelAPI *api, int requested, int *drive);
/* Preserve the installer refusal codes. */
static inline int platform_hdprep_select_default(KernelAPI *api, int *drive)
{
    int rc = platform_hdprep_select(api, HDPREP_DRIVE_DEFAULT, drive);
    if (rc == HDPREP_E_NO_HDD) return OS32_ERR_IO;
    if (rc == HDPREP_E_AMBIGUOUS) return OS32_ERR_BUSY;
    return rc;
}

int platform_hdprep_check(KernelAPI *api, int drive, HdprepGeom *geometry);
void platform_hdprep_describe(KernelAPI *api, const HdprepPlan *plan);
int platform_hdprep_probe(KernelAPI *api, const HdprepPlan *plan);
int platform_hdprep_partition(KernelAPI *api, const HdprepPlan *plan);
/* Both installer front ends share this target and its verified partition. */
int platform_install_target(KernelAPI *api, InstTarget *target);
int platform_install_partition(KernelAPI *api, const InstTarget *target);

int platform_install_check_media(KernelAPI *api, const u32 *sizes, u32 kernel_len);
int platform_install_identify(KernelAPI *api);
#ifdef PLATFORM_HAS_STAGE2_MAINTENANCE
typedef struct {
    const char *current, *next, *serial, *sectors;
} Stage2Confirm;

int platform_install_stage2(KernelAPI *api, int restore, const char *image,
                            const Stage2Confirm *confirm);
#endif
/* The machine lists required assets in matching directory/package order and
 * chooses deployment before copying or after destination verification. */
extern const char *const platform_boot_paths[PLATFORM_BOOT_COUNT];
extern const char *const platform_boot_entries[PLATFORM_BOOT_COUNT];
int platform_install_directory_boot(KernelAPI *api, const InstTarget *target,
                                    const u32 *sizes, u8 *scratch, int capacity);
int platform_install_package_boot(KernelAPI *api, const InstTarget *target,
                                  const u8 *const *assets, const u32 *sizes);

#endif
