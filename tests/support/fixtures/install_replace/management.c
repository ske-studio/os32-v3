/* HDD installation design §3 and §6 P1-2. Keep the real begin/format/table/
 * COMMIT path, replacing the IDE medium, mount table and deferred I/O only. */
#include "sys/kern/dev/install_management.c"
#include "install_backend.h"
#include "install_apm.h"
#include "hdprep_plan_contract.h"
#include "sys/dev/ata/ide.h"
#include "sys/fs/ext2/ext2_layout.h"
#include "lib/crc32_core.inc"

enum { CAPACITY = PM_ROOT_START + (HDPREP_MIN_MB * HDPREP_SECTORS_PER_MB) };
static u8 table[4][512], saved[4][512], super[512];
static unsigned restores, publications;
unsigned input_test_irq;
static u32 bound;
static int bad_verify;

void __attribute__((no_instrument_function)) __cyg_profile_func_enter(void *fn, void *caller)
{
    if (fn == (void *)restore) ++restores;
}
void __attribute__((no_instrument_function)) __cyg_profile_func_exit(void *fn, void *caller) {}
int res_owner_get(void) { return 1; }
int exec_disk_write_allowed(void) { return 1; }
int ide_drive_present(int unit) { return unit == 0; }
int ide_range_ok(int unit, u32 start, u32 n) { return !unit && start <= CAPACITY && n <= CAPACITY-start; }
int ide_install_identify(u32 unit, IdeInfo *info, char *serial)
{
    info->phys_sector_size = 512;
    info->total_sectors = CAPACITY;
    __builtin_memset(serial, 'S', IDE_SERIAL_LEN);
    return 0;
}
int ide_install_read(u32 unit, u32 lba, void *dst)
{
    if (unit) return -1;
    if (lba < 4) __builtin_memcpy(dst, table[lba], 512);
    else if (lba == PM_ROOT_START + 2) {
        if (bad_verify) return OS32_ERR_IO;
        __builtin_memcpy(dst, super, 512);
    } else return -1;
    return 0;
}
int ide_install_read_many(u32 unit, u32 lba, u32 n, void *dst)
{
    for (u32 i = 0; i < n; ++i)
        if (ide_install_read(unit, lba+i, (u8 *)dst+i*512)) return OS32_ERR_IO;
    return 0;
}
int ide_install_write(u32 unit, u32 lba, u32 n, const void *src)
{
    if (unit || lba >= 4 || n > 4-lba) return OS32_ERR_IO;
    __builtin_memcpy(table[lba], src, n*512);
    return 0;
}
int ide_install_flush(u32 unit) { return 0; }
int vfs_dev_mount_count(int unit) { return 0; }
int vfs_install_precheck(u32 unit) { return 0; }
int vfs_install_detach(u32 unit) { return 0; }
void vfs_install_discard(u32 unit) {}
int pm_install_bind(const InstallPlanV1 *plan, u32 generation) { bound = generation; return 0; }
void pm_install_publish(u32 unit) { if (bound) ++publications; }
void pm_install_invalidate(u32 unit) { bound = 0; }
int pm_install_is_view(Device *dev) { return 0; }
int pm_install_view_unit(unsigned logical, u32 *unit) { return 0; }
int pm_install_resolve(Device *dev, u32 lba, u32 n, u32 *unit, u32 *phys, u32 *gen) { return 0; }
extern void free(void *);
void *kmalloc(u32 n) { return malloc(n); }
void kfree(void *p) { free(p); }

static int prepare(const InstallPlanV1 *p, u32 *handle)
{
    struct install_access io;
    u8 next[4][512];
    int handled;
    int rc = install_begin_replace(p, handle);
    if (rc) return 1;
    if (install_format_begin(&io, 0, PM_ROOT_START, p->root_ext2.sectors) ||
        install_format_finish(&io, 0)) return 2;
    pm_apm_header(next[0], CAPACITY);
    pm_apm_entry(next[1], 3, &p->map);
    pm_apm_entry(next[2], 3, &p->boot_hfs);
    pm_apm_entry(next[3], 3, &p->root_ext2);
    for (u32 i=0; i<4; ++i)
        if (install_raw_io(&io, 0, i, 1, 0, next[i], 1, &handled) || !handled) return 3;
    return memcmp(table, next, sizeof(next)) ? 4 : 0;
}
int main(void)
{
    char serial[IDE_SERIAL_LEN];
    __builtin_memset(serial, 'S', sizeof(serial));
    __builtin_memset(saved, 0x53, sizeof(saved));
    __builtin_memcpy(table, saved, sizeof(saved));
    InstallPlanV1 p = {.version=1, .size=sizeof(p), .capacity=CAPACITY, .sector_bytes=512,
        .original_table_sectors=4, .lba0_sectors=1, .map={1,1,PM_MAP_SECTORS,1},
        .boot_hfs={2,PM_HFS_START,PM_HFS_SECTORS,2}, .root_ext2={3,PM_ROOT_START,(HDPREP_MIN_MB * HDPREP_SECTORS_PER_MB),3},
        .serial_crc=crc32_core_final(crc32_core_update(CRC32_INIT,serial,sizeof(serial))),
        .original_table_crc=crc32_core_final(crc32_core_update(CRC32_INIT,saved,sizeof(saved)))};
    Ext2Layout layout;
    if (ext2_layout_plan((HDPREP_MIN_MB * HDPREP_SECTORS_PER_MB), 32, &layout)) return 1;
    __builtin_memcpy(super+4, &layout.total_blocks, 4);
    super[56]=0x53;
    super[57]=0xef;
    for (int scenario=0; scenario<3; ++scenario) {
        struct install_access pin;
        u32 handle, denied;
        if (prepare(&p, &handle)) return 2;
        if (scenario && install_rescan(handle)) return 3;
        if (scenario == 1 && install_admit(&pin, 0, INSTALL_READ, 0, 1, 0)) return 4;
        bad_verify = scenario == 2;
        unsigned before = restores;
        int rc = install_end(handle, OS32_INSTALL_END_COMMIT);
        bad_verify = 0;
        if (rc >= 0 || publications || restores != before+1 ||
            install_end(handle, OS32_INSTALL_END_ABORT) != OS32_ERR_STALE) return 5;
        if (scenario == 1) {
            if (install_begin_replace(&p, &denied) != OS32_ERR_BUSY) return 6;
            install_complete(&pin);
            install_retry_recovery();
        }
        if (memcmp(saved, table, sizeof(saved))) return 7;
    }
    u32 handle;
    return prepare(&p,&handle) || install_rescan(handle) ||
           install_end(handle,OS32_INSTALL_END_COMMIT) || publications != 1;
}
