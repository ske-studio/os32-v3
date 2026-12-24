/* HDD installation design §3 and §6 P1-2. Keep the real begin/format/table/
 * COMMIT path, replacing the IDE medium, mount table and deferred I/O only. */
#include "host.h"
#include "../fail.h"
#include "ext2_medium_contract.h"
#include "sys/kern/dev/install_management.c"
#include "install_backend.h"
#include "install_apm.h"
#include "hdprep_plan_contract.h"
#include "sys/dev/ata/ide.h"
#include "sys/fs/ext2/ext2_layout.h"
#include "lib/crc32_core.inc"

enum { CAPACITY = PM_ROOT_START + (HDPREP_MIN_MB * HDPREP_SECTORS_PER_MB) };
static u8 table[6][512], saved[4][512], super[512];
static unsigned restores;
unsigned input_test_irq;
static u32 last_lba, single_reads, bulk_reads, bulk_writes, raw_entries;
static int fail_flush;
static int bad_verify;

void __attribute__((no_instrument_function)) __cyg_profile_func_enter(void *fn, void *caller)
{
    if (fn == (void *)restore) ++restores;
    if (fn == (void *)install_raw_io) ++raw_entries;
}
void __attribute__((no_instrument_function)) __cyg_profile_func_exit(void *fn, void *caller) {}
int res_owner_get(void) { return 1; }
int exec_disk_write_allowed(void) { return 1; }
static int read_one(u32 unit, u32 lba, void *dst)
{
    last_lba = lba;
    if (unit) return -1;
    if (lba < 6) __builtin_memcpy(dst, table[lba], 512);
    else if (lba == PM_ROOT_START + 2) {
        if (bad_verify) return OS32_ERR_IO;
        __builtin_memcpy(dst, super, 512);
    } else if (lba == PM_ROOT_START) __builtin_memset(dst, 0x93, 512);
    else return -1;
    return 0;
}
static int read_many(Device *dev, u32 lba, int n, void *dst)
{
    ++bulk_reads;
    for (int i = 0; i < n; ++i)
        if (read_one(dev->bus_id, lba+i, (u8 *)dst+i*512)) return OS32_ERR_IO;
    return 0;
}
static int write_many(Device *dev, u32 lba, int n, const void *src)
{
    ++bulk_writes;
    last_lba = lba;
    if (!dev->bus_id && lba == PM_ROOT_START && n == 1) return 0;
    if (dev->bus_id || lba >= 4 || n > 4-lba) return OS32_ERR_IO;
    __builtin_memcpy(table[lba], src, n*512);
    return 0;
}
static int disk_ioctl(Device *dev, int cmd, void *arg)
{
    if (cmd == DEV_BLOCK_IDENTIFY) {
        struct dev_identify *id = arg;
        id->info.phys_sector_size = 512;
        id->info.total_sectors = CAPACITY;
        __builtin_memset(id->serial, 'S', sizeof(id->serial));
        return 0;
    }
    if (cmd == DEV_BLOCK_RANGE) {
        struct dev_range *r = arg;
        return r->lba <= CAPACITY && r->count <= CAPACITY-r->lba;
    }
    if (cmd == DEV_BLOCK_READ_ONE) {
        struct dev_one *r = arg;
        ++single_reads;
        return read_one(dev->bus_id, r->lba, r->dst);
    }
    return cmd == DEV_BLOCK_FLUSH && !fail_flush ? 0 : -1;
}

static Device parent = {.bus_type = DEV_BUS_IDE, .sect_size = 512, .total_sects = CAPACITY,
                        .ioctl = disk_ioctl, .blk_read_u32 = read_many, .blk_write_u32 = write_many};
int vfs_dev_mount_count(int unit) { return 0; }
int vfs_install_precheck(u32 unit) { return 0; }
int vfs_install_detach(u32 unit) { return 0; }
void vfs_install_discard(u32 unit) {}
void *kmalloc(u32 n) { return allocate(n); }
void kfree(void *p) { release(p); }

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
void ext2_read_cache_reset(void) {}
int platform_part_resolve(int unit, u32 number, u32 *start, u32 *len, int *later) { abort(); }
int ext2_format_range(const struct ext2_medium_ops *ops, int drv, u32 base, u32 length,
                      u32 sectors, const struct install_access *access)
{
    FAIL_IF(drv || base != PM_ROOT_START || length != CAPACITY-base || sectors != length,
            "pm-format-range");
    return 0;
}

int main(void)
{
    dev_init();
    if (dev_bind_raw_disk(0, &parent)) return 8;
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
        if (rc >= 0 || restores != before+1 ||
            install_end(handle, OS32_INSTALL_END_ABORT) != OS32_ERR_STALE) return 5;
        if (scenario == 1) {
            if (install_begin_replace(&p, &denied) != OS32_ERR_BUSY) return 6;
            install_complete(&pin);
            install_retry_recovery();
        }
        if (dev_find("hd0") || memcmp(saved, table, sizeof(saved))) return 7;
    }
    u32 handle;
    u8 bytes[512];
    if (prepare(&p,&handle) || install_rescan(handle)) return 9;
    Device *view = dev_find("hd0");
    unsigned before = bulk_writes, raw = raw_entries;
    if (!view || dev_blk_write_lba(view, 0, 1, bytes) || bulk_writes != before+1 ||
        last_lba != PM_ROOT_START || raw_entries != raw) return 10;
    before = single_reads;
    if (dev_blk_read_lba(view, 0, 1, bytes) || single_reads != before+1 ||
        bytes[0] != 0x93 || raw_entries != raw) return 11;
    if (dev_blk_read_lba(view, p.root_ext2.sectors, 1, bytes) != IDE_ERR_RANGE ||
        single_reads != before+1) return 12;
    before = restores;
    bad_verify = 1;
    if (!dev_blk_read_lba(view, 2, 1, bytes) || last_lba != PM_ROOT_START+2) return 13;
    bad_verify = 0;
    install_retry_recovery();
    if (restores != before+1 || memcmp(saved, table, sizeof(saved)) ||
        raw_entries != raw || dev_find("hd0")) return 14;

    if (prepare(&p,&handle) || install_rescan(handle)) return 15;
    fail_flush = 1;
    if (!install_end(handle,OS32_INSTALL_END_COMMIT)) return 16;
    fail_flush = 0;
    install_retry_recovery();
    if (memcmp(saved, table, sizeof(saved))) return 17;

    if (prepare(&p,&handle) || install_rescan(handle) ||
        install_end(handle, OS32_INSTALL_END_COMMIT)) return 18;
    view = dev_find("hd0");
    before = bulk_writes;
    if (!view || dev_blk_write_lba(view, 0, 1, bytes) != IDE_ERR_RANGE ||
        bulk_writes != before) return 19;
    before = bulk_reads;
    if (dev_blk_read_lba(view, 0, 1, bytes) || bytes[0] != 0x93 ||
        last_lba != PM_ROOT_START || bulk_reads != before+1) return 20;
    if (dev_blk_read_lba(&parent, 0, 1, bytes) || bytes[0] != 'E' ||
        last_lba || bulk_reads != before+2) return 21;
    /* fdisk §7 S. Put another HFS and UNIX partition before #2 on disk. */
    const InstallPlanPartitionV1 parts[] = {
        {1, 1, 31, 1}, p.boot_hfs, p.root_ext2, {4, 32, 16, 2}, {5, 48, 16, 3}
    };
    for (int i = 0; i < 5; ++i) pm_apm_entry(table[i+1], 5, &parts[i]);
    table[4][300] = 0xab;
    u8 original[sizeof(table)];
    memcpy(original, table, sizeof(table));
    before = bulk_writes;
    FAIL_IF(platform_install_format_hd(0, p.root_ext2.sectors) ||
            bulk_writes != before || memcmp(original, table, sizeof(table)), "pm-duplicate-types");
    return 0;
}
