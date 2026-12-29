/* Machine operations used by the resident shell and installers. */
#ifndef PLATFORM_INSTALL_BOOT_H
#define PLATFORM_INSTALL_BOOT_H

#include "userland/system/inst_hdd.h"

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

/* /hd0 に載っていなければ、自動マウント先 /hdN を調べる。 */
static inline const char *hdprep_mount_device(KernelAPI *api, const char *device,
                                               char prefix[5])
{
    prefix[0] = '/';
    prefix[1] = device[0];
    prefix[2] = device[1];
    prefix[3] = '0';
    prefix[4] = 0;
    const char *dev = api->vfs_devname(prefix);
    if ((!dev || !*dev) && device[2] != '0') {
        prefix[3] = device[2];
        dev = api->vfs_devname(prefix);
    }
    return dev;
}

int platform_hdprep_check(KernelAPI *api, int drive, HdprepGeom *geometry);
void platform_hdprep_describe(KernelAPI *api, const HdprepPlan *plan);
int platform_hdprep_partition(KernelAPI *api, const HdprepPlan *plan);
/* Both installer front ends share this target and its verified partition. */
int platform_install_target(KernelAPI *api, InstTarget *target);

int platform_install_check_media(KernelAPI *api, const u32 *sizes, u32 kernel_len);
int platform_install_identify(KernelAPI *api);
typedef struct {
    const char *current, *next, *serial, *sectors;
} Stage2Confirm;

#include "sys/include/ide_contract.h"
enum { STAGE2_CHUNK = 8192 };
typedef struct { int drive; u32 bytes; IdeInfo info; char range[24]; } Stage2Area;
typedef struct {
    const char *rescue_root, *rescue_source;
    int (*target)(KernelAPI *, int drive, int hdd, Stage2Area *);
    int (*disk)(KernelAPI *, const Stage2Area *, u32 off, u8 *buf, u32 n, int write);
    int (*open)(KernelAPI *, const Stage2Area *, const char *file);
    int (*next)(KernelAPI *, const Stage2Area *, u32 off, u8 *buf, u32 n);
    void (*close)(KernelAPI *);
} Stage2Ops;

int inst_stage2(KernelAPI *, const Stage2Ops *, int drive, int restore,
                const char *image, const Stage2Confirm *);
int platform_install_stage2(KernelAPI *api, int drive, int restore, const char *image,
                            const Stage2Confirm *confirm);
/* The machine lists required assets in matching directory/package order and
 * chooses deployment before copying or after destination verification. */
extern const char *const platform_boot_paths[PLATFORM_BOOT_COUNT];
extern const char *const platform_boot_entries[PLATFORM_BOOT_COUNT];
int platform_install_directory_boot(KernelAPI *api, const InstTarget *target,
                                    const u32 *sizes, u8 *scratch, int capacity);
int platform_install_package_boot(KernelAPI *api, const InstTarget *target,
                                  const u8 *const *assets, const u32 *sizes);

#endif
