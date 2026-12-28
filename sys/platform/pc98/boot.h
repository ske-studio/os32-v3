#ifndef PC98_BOOT_H
#define PC98_BOOT_H
#include "types.h"

struct boot_context { u32 drive; const char *root_dev, *root_fs; };

void pc98_d2_bind(void);
void platform_boot_capture(void);
void pc98_boot_dma(void);
void pc98_boot_input(void);
void pc98_boot_floppy(u32 drive);
void pc98_boot_dev_fs(void);
void pc98_boot_pci_enum(void);
void pc98_boot_disk(void);
void pc98_boot_auto_mount(void);
void pc98_boot_font(void);
void pc98_boot_resources(void);
void pc98_boot_nic_legacy(void);
#endif
