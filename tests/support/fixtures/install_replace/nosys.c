/* HDD installation design §6. Exercise the generated slot on the PC-98
 * machine configuration with valid input/output ranges and an attached disk. */
#include "sys/kern/dev/install_management.c"

int wrap_install_begin_replace(const InstallPlanV1 *, u32 *);
static InstallPlanV1 plan = {.version=1, .size=sizeof(plan), .capacity=40000,
    .sector_bytes=512, .original_table_sectors=4, .lba0_sectors=1,
    .map={1,1,63,1}, .boot_hfs={2,64,16384,2}, .root_ext2={3,16448,23552,3}};
static u8 disk[40000][512], original[sizeof(disk)];
static u32 handle = 0xbeef;
int wrap_ide_flush(int drv);
static int allowed, flushes;
int exec_disk_write_allowed(void) { return allowed; }
int platform_ide_flush(int drv)
{
    flushes++;
    return drv == 1 ? OS32_ERR_IO : 0;
}
int ring3_user_ranges_writable(u32 a,u32 n,u32 b,u32 m)
{
    return a == (u32)&handle && n == sizeof(handle) && !b && !m;
}
int ring3_user_range_ok(u32 a,u32 n) { return a == (u32)&plan && n == sizeof(plan); }
void ring3_fault_kill(void) { __builtin_trap(); }
int ide_write_sector(int unit, u32 lba, const void *buf)
{
    if (unit || lba >= 40000) return OS32_ERR_IO;
    __builtin_memcpy(disk[lba], buf, 512);
    return 0;
}
int main(void)
{
    if (wrap_ide_flush(0) != -1 || flushes) return 2;
    allowed = 1;
    if (wrap_ide_flush(0) || wrap_ide_flush(1) != OS32_ERR_IO || flushes != 2) return 2;
    __builtin_memset(disk, 0xa5, sizeof(disk));
    __builtin_memcpy(original, disk, sizeof(disk));
    int rc = wrap_install_begin_replace(&plan, &handle);
    return rc != OS32_ERR_NOSYS || handle != 0xbeef || last_handle ||
           units[0].state != AVAILABLE || memcmp(disk, original, sizeof(disk));
}
