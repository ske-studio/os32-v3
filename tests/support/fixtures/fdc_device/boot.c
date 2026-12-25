/* Run the product boot callback with failed fd1 registration. */
#include "sys/platform/pc98/boot.c"
#include "kstring.h"

static int displayed_ng, logged, continued, filesystems;
const struct ext2_medium_ops ext2_medium_ide_ops, ext2_medium_loop_ops, ext2_medium_usb_ops;
const struct SfsSessionFg sfs_session_fg;
int __real_dev_register(Device *dev);

int __wrap_dev_register(Device *dev)
{
    return !kstrcmp(dev->name, "fd1") ? -1 : __real_dev_register(dev);
}
void tvram_print(int x, int y, const char *str, u8 color)
{
    if (!kstrcmp(str, "NG")) displayed_ng++;
}
void __cdecl kprintf(u8 attr, const char *fmt, ...)
{
    if (!kstrcmp(fmt, "[fdc] device registration failed\n")) logged++;
}
void loop_dev_init(void) { continued = dev_count() == 0; }
void path_init(void) {}
void path_set_device_validator(PathDeviceValidator fn) {}
int dev_name_present(const char *name) { return dev_find(name) != 0; }
int ext2_medium_register(int kind, const struct ext2_medium_ops *ops) { return 0; }
int ext2_init(void) { filesystems++; return 0; }
int fatfs_init(void) { filesystems++; return 0; }
int fatx_resident_init(void) { filesystems++; return 0; }
int hostdrvfs_init(void) { filesystems++; return 0; }
int serialfs_init(void) { filesystems++; return 0; }
void serialfs_session_set_fg(const struct SfsSessionFg *fg) {}

int probe(void)
{
    pc98_boot_dev_fs(0);
    return !(displayed_ng && logged && continued && filesystems == 5);
}
