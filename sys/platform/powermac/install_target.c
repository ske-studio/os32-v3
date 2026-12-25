#include "msg_inst.h"
#include "msg/os32_msg.h"
#include "sys/include/platform_install_boot.h"
#include "sys/include/ide_contract.h"
#include "install_apm.h"
#include "apm.h"
#include "lib/crc32_core.inc"

static u32 handle;
static int commit_failure_reported;
/* Directory install inspects before checking its source files. Keep this
 * read-only result until target preparation; begin validates it on the disk. */
static HdprepGeom identified;
static int identified_drive = -1;

static u32 map_word(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static int has_type(const u8 *block, const char *type)
{
    unsigned i;
    for (i = 0; type[i]; ++i)
        if (block[48+i] != (u8)type[i]) return 0;
    return !block[48+i];
}

int platform_format_info(KernelAPI *api, int unit, unsigned number, unsigned *sectors)
{
    u8 block[512];
    if (api->ide_read_sector(unit, 1, block)) return -1;
    if (number > map_word(block + 4)) return -3;
    if (api->ide_read_sector(unit, number, block)) return -1;
    *sectors = map_word(block + 12);
    if (has_type(block, "Apple_UNIX_SVR2")) return 0;
    if (has_type(block, "DOS_FAT_16")) return 16;
    if (has_type(block, "DOS_FAT_32")) return 32;
    return -13;
}

static int read_table(KernelAPI *api, int unit, u32 lba, u8 *block)
{
    int rc = api->ide_read_sector(unit, lba, block);
    if (rc == OS32_ERR_BUSY) return HDPREP_E_BUSY;
    return rc ? HDPREP_E_IO : 0;
}

/* Reuse the two OS32 slots in an existing map. Other entries, including
 * their table bytes, are left alone. begin independently checks this plan. */
/* Other partitions in the map that a reinstall leaves alone. Free space does not count. */
static u32 kept_parts;

static int inspect_map(KernelAPI *api, HdprepGeom *g, u8 *block, u32 *crc)
{
    InstallPlanV1 *p = &g->media;
    struct pm_partition seen[PM_APM_MAX_ENTRIES];
    u32 count = 1;
    kept_parts = 0;
    if (block[0] != 'E' || block[1] != 'R' || block[2] != 2 || block[3] ||
        map_word(block+4) != p->capacity) return HDPREP_E_PT_USED;
    for (u32 i = 0; i < count; ++i) {
        int rc = read_table(api, p->raw_unit, i+1, block);
        if (rc) return rc;
        *crc = crc32_core_update(*crc, block, 512);
        if (!i) count = map_word(block+4);
        u32 start = map_word(block+8), n = map_word(block+12);
        if (block[0] != 'P' || block[1] != 'M' || !block[48] ||
            count != map_word(block+4) || count < 3 || count > PM_APM_MAX_ENTRIES ||
            !start || !n || start >= p->capacity || n > p->capacity-start)
            return HDPREP_E_PT_USED;
        for (u32 j = 0; j < i; ++j)
            if (start < seen[j].start + seen[j].sectors && seen[j].start < start+n)
                return HDPREP_E_PT_USED;
        seen[i] = (struct pm_partition){start,n};
        if (has_type(block, pm_types[0]) != (i == 0)) return HDPREP_E_PT_USED;
        if (i == 0) {
            if (start != 1 || n < count) return HDPREP_E_PT_USED;
            p->map = (InstallPlanPartitionV1){1, start, n, 1};
        } else if (i <= 2) {
            if (!has_type(block, pm_types[i])) {
                if (!has_type(block, "Apple_Free")) return HDPREP_E_PT_USED;
                g->table_writes |= 1u << (i+1);
            }
            InstallPlanPartitionV1 part = {i+1, start, n, i+1};
            if (i == 1) {
                if (n != PM_HFS_SECTORS) return HDPREP_E_PT_USED;
                p->boot_hfs = part;
            } else p->root_ext2 = part;
        } else if (!has_type(block, "Apple_Free")) ++kept_parts;
    }
    p->original_table_sectors = count+1;
    p->lba0_sectors = 0;
    return 0;
}

int platform_hdprep_select(KernelAPI *api, int requested, int *drive)
{
    if (requested != HDPREP_DRIVE_DEFAULT) {
        if ((unsigned)requested >= IDE_MAX_DRIVES) return HDPREP_E_UNSUPPORTED;
        if (!api->ide_drive_present(requested)) return HDPREP_E_NO_HDD;
        *drive = requested;
        return 0;
    }
    int selected = -1;
    for (int i = 0; i < IDE_MAX_DRIVES; ++i) {
        if (!api->ide_drive_present(i)) continue;
        if (selected >= 0) return HDPREP_E_AMBIGUOUS;
        selected = i;
    }
    if (selected < 0) return HDPREP_E_NO_HDD;
    *drive = selected;
    return 0;
}

static int inspect(KernelAPI *api, int selected, HdprepGeom *g, int installer)
{
    IdeInfo info;
    u8 block[512];
    if (api->ide_identify(selected, &info)) return HDPREP_E_IO;
    if (info.phys_sector_size != 512) return HDPREP_E_SECLEN;
    for (int i = IDE_SERIAL_LEN-1; i >= 0 && !info.serial[i]; --i) info.serial[i] = ' ';
    g->drive = selected;
    g->table_writes = 0;
    g->media = (InstallPlanV1){
        .version = 1, .size = sizeof(g->media), .raw_unit = selected,
        .capacity = info.total_sectors, .sector_bytes = 512, .original_table_sectors = 2,
        .serial_crc = crc32_core_final(crc32_core_update(CRC32_INIT, info.serial, IDE_SERIAL_LEN)),
        .map = {1, 1, PM_MAP_SECTORS, 1}, .boot_hfs = {2, PM_HFS_START, PM_HFS_SECTORS, 2}, .lba0_sectors = 1
    };
    int rc = read_table(api, selected, 0, block);
    if (rc) return rc;
    u32 crc = crc32_core_update(CRC32_INIT, block, sizeof(block));
    InstallPlanV1 fresh = g->media;
    int foreign = 0;
    if (block[0] == 'E') {
        rc = inspect_map(api, g, block, &crc);
        if (rc && (rc != HDPREP_E_PT_USED || !installer)) return rc;
        foreign = rc != 0;
        if (!rc && installer) {
            if (g->table_writes) {
                api->kprintf(ATTR_YELLOW, "%s", os32_msg(M_INST_RUN_HDPREP));
                return HDPREP_E_PT_USED;
            }
            HdprepPlan reusable;
            foreign = hdprep_plan(g, INST_PART_MB, &reusable) == HDPREP_E_TOO_SMALL;
        }
    } else {
        g->table_writes = 0xf;
        u32 limit = fresh.capacity < PM_HFS_START ? fresh.capacity : PM_HFS_START;
        for (u32 i = 0; i < limit && !foreign; ++i) {
            if (i) {
                rc = read_table(api, selected, i, block);
                if (rc) return rc;
            }
            if (i == 1) crc = crc32_core_update(crc, block, sizeof(block));
            for (unsigned j = 0; j < sizeof(block); ++j) {
                if (block[j]) {
                    if (!installer) return HDPREP_E_PT_USED;
                    foreign = 1;
                    break;
                }
            }
        }
    }
    g->replace = foreign;
    if (foreign) {
        if (api->dev_mount_count(selected) != 0) return OS32_ERR_BUSY;
        if (fresh.capacity < 4) return HDPREP_E_TOO_SMALL;
        g->media = fresh;
        g->media.original_table_sectors = 4;
        g->table_writes = 0xf;
        crc = CRC32_INIT;
        for (u32 i = 0; i < 4; ++i) {
            rc = read_table(api, selected, i, block);
            if (rc) return rc;
            crc = crc32_core_update(crc, block, sizeof(block));
        }
    }
    g->media.original_table_crc = crc32_core_final(crc);
    return 0;
}

int hdprep_plan(const HdprepGeom *g, unsigned long mb, HdprepPlan *out)
{
    u32 start = g->media.boot_hfs.start_lba + g->media.boot_hfs.sectors;
    if (g->media.root_ext2.entry) start = g->media.root_ext2.start_lba;
    u32 limit = pm_partition_limit(g->media.capacity);
    if (mb < HDPREP_MIN_MB || mb > HDPREP_MAX_MB ||
        start >= limit) return HDPREP_E_TOO_SMALL;
    u32 length = mb * HDPREP_SECTORS_PER_MB;
    if (length > limit-start) length = limit-start;
    if (g->media.root_ext2.entry) {
        if (g->media.root_ext2.sectors > length) return HDPREP_E_TOO_SMALL;
        length = g->media.root_ext2.sectors;
    }
    if (length < HDPREP_MIN_MB * HDPREP_SECTORS_PER_MB) return HDPREP_E_TOO_SMALL;
    *out = (HdprepPlan){.drive = g->drive, .start = start, .len = length,
                        .media = g->media, .table_writes = g->table_writes};
    out->media.root_ext2 = (InstallPlanPartitionV1){3, start, length, 3};
    return 0;
}

int platform_hdprep_check(KernelAPI *api, int drive, HdprepGeom *g)
{
    return inspect(api, drive, g, 0);
}

void platform_hdprep_describe(KernelAPI *api, const HdprepPlan *p)
{
    const InstallPlanV1 *m = &p->media;
    if (m->lba0_sectors) {
        api->kprintf(0xe1, os32_msg(M_INST_NEW_APM), p->drive);
    } else {
        api->kprintf(0xe1, "IDE %d: existing APM (%u entries), original table CRC %08x.\n",
                     p->drive, m->original_table_sectors-1, m->original_table_crc);
        for (unsigned i = 2; i <= 3; ++i)
            if (p->table_writes & (1u << i))
                api->kprintf(0xe1, "  %s #%u %s %s.\n", os32_msg(M_INST_APPLE_FREE),
                             i, os32_msg(M_INST_REPLACE_WITH), pm_types[i-1]);
    }
    api->kprintf(0xe1, "  #1 Apple_partition_map %u+%u, #2 Apple_HFS %u+%u,"
                 "%s %u+%u sectors (%u MiB). %s\n",
                 m->map.start_lba, m->map.sectors, m->boot_hfs.start_lba,
                 m->boot_hfs.sectors, os32_msg(M_INST_ROOT_ENTRY),
                 p->start, p->len, p->len / HDPREP_SECTORS_PER_MB, os32_msg(M_INST_ROOT_LOSS));
}

static int reserve(KernelAPI *api, const HdprepPlan *p, int replace)
{
    commit_failure_reported = 0;
    return replace ? api->install_begin_replace(&p->media, &handle) :
                     api->install_begin(&p->media, &handle);
}

int platform_hdprep_probe(KernelAPI *api, const HdprepPlan *p)
{
    int rc = reserve(api, p, 0);
    switch (rc) {
    case 0: return 0;
    case OS32_ERR_BUSY:
    case OS32_ERR_FULL:
    case OS32_ERR_NOSPC: rc = HDPREP_E_BUSY; break;
    case OS32_ERR_INVAL: rc = HDPREP_E_INVAL; break;
    default:             rc = HDPREP_E_IO; break;
    }
    return rc;
}

int pm_hdprep_finish(KernelAPI *api, int success)
{
    if (!handle) return 0;
    int rc = api->install_end(handle, success ? OS32_INSTALL_END_COMMIT : OS32_INSTALL_END_ABORT);
    if (rc && success) {
        api->install_end(handle, OS32_INSTALL_END_ABORT);
    }
    handle = 0;
    return rc;
}

int pm_install_finish(KernelAPI *api, int success)
{
    int rc = pm_hdprep_finish(api, success);
    if (rc && success) {
        api->kprintf(ATTR_RED, os32_msg(M_INST_RESERVATION), rc);
        commit_failure_reported = 1;
    }
    return rc;
}

int platform_hdprep_partition(KernelAPI *api, const HdprepPlan *p)
{
    u8 sector[512];
    const InstallPlanPartitionV1 *parts[] = {&p->media.map, &p->media.boot_hfs, &p->media.root_ext2};
    int rc = 0;
    u32 count = p->media.original_table_sectors-1;
    if (p->media.lba0_sectors) {
        count = 3;
        pm_apm_header(sector, p->media.capacity);
        rc = api->ide_write_sector(p->drive, 0, sector);
    }
    for (unsigned i = 0; !rc && i < 3; ++i) {
        if (!(p->table_writes & (1u << parts[i]->entry))) continue;
        pm_apm_entry(sector, count, parts[i]);
        rc = api->ide_write_sector(p->drive, parts[i]->entry, sector);
    }
    if (!rc) {
        rc = api->install_rescan(handle);
        if (rc) handle = 0;
    }
    return rc;
}

static int target_refused(KernelAPI *api, int rc)
{
    if (rc == HDPREP_E_BUSY)
        return inst_hdd_refused(api, os32_msg(M_INST_BUSY), OS32_ERR_BUSY);
    if (rc == HDPREP_E_IO || rc == HDPREP_E_SECLEN) rc = OS32_ERR_IO;
    const char *reason = rc == OS32_ERR_IO ? os32_msg(M_INST_READ_DISK) :
                         rc == OS32_ERR_BUSY ? os32_msg(M_INST_ALREADY_MOUNTED) : inst_reason(rc);
    return inst_hdd_refused(api, reason, rc);
}

static int install_select(KernelAPI *api, int *drive)
{
    int rc = platform_hdprep_select_default(api, drive);
    if (rc) return inst_hdd_refused(api, rc == OS32_ERR_BUSY ? os32_msg(M_INST_MANY) : os32_msg(M_INST_NONE), rc);
    return 0;
}

int platform_install_identify(KernelAPI *api)
{
    int drive, rc = install_select(api, &drive);
    identified_drive = -1;
    if (rc) return rc;
    rc = inspect(api, drive, &identified, 1);
    if (rc) return target_refused(api, rc);
    identified_drive = drive;
    return rc;
}

int platform_install_target(KernelAPI *api, InstTarget *t)
{
    HdprepGeom g;
    int drive, rc = install_select(api, &drive);
    if (rc) { identified_drive = -1; return rc; }
    if (drive == identified_drive) g = identified;
    else rc = inspect(api, drive, &g, 1);
    identified_drive = -1;
    if (rc) return target_refused(api, rc);
    if (api->ide_write_sectors(g.drive, 0, 0, 0)) {
        api->kprintf(0x41, "%s", os32_msg(M_INST_AUTHORIZE));
        return OS32_ERR_INVAL;
    }
    rc = hdprep_plan(&g, INST_PART_MB, &t->plan);
    if (rc) return target_refused(api, rc);
    t->root_number = g.media.root_ext2.entry;
    if (g.replace) {
        t->erase_code = HDPREP_E_PT_USED;
        t->erase_needed = 1;
        t->erase_description = os32_msg(M_INST_OVERWRITE);
    }
    return rc;
}

void inst_hdd_describe(KernelAPI *api, const InstTarget *t)
{
    if (t->erase_needed)
        inst_print(api->kprintf, 0xe1, M_INST_REPLACE,
                     t->plan.drive, t->plan.media.capacity);
    platform_hdprep_describe(api, &t->plan);
    if (!t->erase_needed && kept_parts)
        api->kprintf(0xe1, os32_msg(M_INST_KEPT), kept_parts);
    api->kprintf(0xe1, "%s", os32_msg(M_INST_HFS));
}

void inst_hdd_incomplete(KernelAPI *api, const char *what, int rc)
{
    if (commit_failure_reported) return;
    pm_hdprep_finish(api, 0);
    inst_print(api->kprintf, 0x41, M_INST_PM_INCOMPLETE, what, rc);
}

int inst_hdd_release(KernelAPI *api, InstTarget *t)
{
    int rc = reserve(api, &t->plan, t->erase_needed);
    if (rc && t->umount_hd0) {
        api->kprintf(ATTR_RED, os32_msg(M_INST_RESERVE_FAIL), rc);
        api->kprintf(ATTR_RED, "%s",
                     os32_msg(M_INST_NO_ERASE));
        return rc;
    }
    if (rc) return inst_hdd_refused(api, os32_msg(M_INST_RESERVE), rc);
    return rc;
}

int platform_install_partition(KernelAPI *api, const InstTarget *t)
{
    int rc = platform_hdprep_partition(api, &t->plan);
    if (rc) inst_hdd_incomplete(api, os32_msg(M_INST_APM), rc);
    return rc;
}

/* PLAN.BIN identifies both reserved ELF fields in the exact distributed HFS. */
const char *const platform_boot_paths[] = {"/cd0/BOOT.HFS", "/cd0/PLAN.BIN"};
const char *const platform_boot_entries[] = {"/boot/boot.hfs", "/boot/plan.bin"};

static int same(const u8 *a, const u8 *b, u32 bytes)
{
    for (u32 i = 0; i < bytes; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

int platform_install_check_media(KernelAPI *api, const u32 *sizes, u32 kernel_len)
{
    if (sizes[0] != PM_HFS_SECTORS * 512 || sizes[1] != 20 || !kernel_len)
        return inst_hdd_refused(api, os32_msg(M_INST_INVALID), OS32_ERR_INVAL);
    return 0;
}

/* BOOT.PKG can exceed the guest heap. Keep one open source fd and stream
 * the selected extent for preflight, deployment and independent readback. */
struct hfs_source {
    int fd;
    u32 offset;
};
static struct hfs_source staged = {.fd = -1};
static u8 descriptor[20];

static int read_source(KernelAPI *api, const struct hfs_source *s, u32 pos, u8 *out, u32 n)
{
    if (s->fd < 0 || api->sys_lseek(s->fd, s->offset+pos, 0) < 0) return OS32_ERR_IO;
    while (n) {
        int got = api->sys_read(s->fd, out, n);
        if (got <= 0 || (u32)got > n) return OS32_ERR_IO;
        n -= got;
        out += got;
    }
    return 0;
}

static int validate_source(KernelAPI *api, const struct hfs_source *s, const u8 *desc, u32 size)
{
    static const u8 empty[20];
    u32 a = map_word(desc+12), b = map_word(desc+16);
    if (map_word(desc) != 0x504d4231 || map_word(desc+4) != size ||
        ((a|b) & 3) || a < 1536 || b < 1536 || a > size-1044 || b > size-1044 ||
        (a < b ? b-a : a-b) < 20) return OS32_ERR_INVAL;
    u8 buf[4096], primary[512];
    if (read_source(api, s, a, buf, sizeof(empty)) || !same(buf, empty, sizeof(empty)) ||
        read_source(api, s, b, buf, sizeof(empty)) || !same(buf, empty, sizeof(empty)) ||
        read_source(api, s, 1024, primary, sizeof(primary)) ||
        primary[0] != 'B' || primary[1] != 'D' ||
        read_source(api, s, size-1024, buf, sizeof(primary)) || !same(primary, buf, 512))
        return OS32_ERR_INVAL;
    u32 crc = crc32_core_update(CRC32_INIT, desc+12, 8);
    for (u32 pos = 0; pos < size;) {
        u32 n = size-pos < sizeof(buf) ? size-pos : sizeof(buf);
        if (read_source(api, s, pos, buf, n)) return OS32_ERR_IO;
        crc = crc32_core_update(crc, buf, n);
        pos += n;
    }
    return map_word(desc+8) == crc32_core_final(crc) ? 0 : OS32_ERR_INVAL;
}

void pm_install_release_assets(KernelAPI *api)
{
    identified_drive = -1;
    if (staged.fd >= 0) api->sys_close(staged.fd);
    staged.fd = -1;
}

static int stage(KernelAPI *api, const char *path, u32 base, const u32 *sizes)
{
    staged.fd = api->sys_open(path, KAPI_O_RDONLY);
    if (staged.fd < 0) return OS32_ERR_IO;
    staged.offset = base;
    int rc = validate_source(api, &staged, descriptor, sizes[0]);
    if (rc) pm_install_release_assets(api);
    return rc;
}

static int read_descriptor(KernelAPI *api, const char *path, u32 offset)
{
    struct hfs_source src = {.fd = api->sys_open(path, KAPI_O_RDONLY), .offset = offset};
    if (src.fd < 0) return OS32_ERR_IO;
    int rc = read_source(api, &src, 0, descriptor, sizeof(descriptor));
    api->sys_close(src.fd);
    return rc;
}

int pm_install_check_directory(KernelAPI *api, const u32 *sizes)
{
    if (platform_install_check_media(api, sizes, 1) ||
        read_descriptor(api, platform_boot_paths[1], 0)) return OS32_ERR_INVAL;
    return stage(api, platform_boot_paths[0], 0, sizes);
}

int pm_install_stage_package(KernelAPI *api, const char *path, const u32 *offsets, const u32 *sizes)
{
    if (platform_install_check_media(api, sizes, 1) ||
        read_descriptor(api, path, offsets[1])) return OS32_ERR_INVAL;
    return stage(api, path, offsets[0], sizes);
}

int platform_install_package_boot(KernelAPI *api, const InstTarget *t,
                                  const u8 *const *assets, const u32 *sizes)
{
    const InstallPlanV1 *p = &t->plan.media;
    (void)assets; /* The package extents stay on the opened medium. */
    const u8 *desc = descriptor;
    if (platform_install_check_media(api, sizes, 1) || p->boot_hfs.sectors > PM_HFS_SECTORS ||
        sizes[0]/512 != p->boot_hfs.sectors || staged.fd < 0) return OS32_ERR_INVAL;
    u8 plan[20], block[8192], check[512];
    const u32 values[] = {p->boot_hfs.entry, p->root_ext2.entry, p->root_ext2.start_lba,
                          p->root_ext2.sectors, p->root_ext2.type};
    for (unsigned i = 0; i < 5; ++i) pm_put_word(plan+i*4, values[i]);
    int rc = api->vfs_sync();
    if (rc) return rc;
    rc = api->sys_umount_checked("/hd0");
    if (rc && rc != OS32_ERR_NOTFOUND) return rc;
    u32 count = p->boot_hfs.sectors;
    for (unsigned pass = 0; pass < 2; ++pass) {
        u32 crc = crc32_core_update(CRC32_INIT, desc+12, 8);
        for (u32 i = 0; i < count; ++i) {
            u32 off = i*512;
            u32 within = off % sizeof(block);
            if (!within) {
                u32 n = sizes[0]-off < sizeof(block) ? sizes[0]-off : sizeof(block);
                rc = read_source(api, &staged, off, block, n);
                if (rc) return rc;
                crc = crc32_core_update(crc, block, n);
            }
            u8 *sector = block+within;
            for (unsigned slot = 0; slot < 2; ++slot) {
                u32 pos = map_word(desc+12+slot*4);
                if (pos+20 <= off || pos >= off+512) continue;
                for (unsigned j = 0; j < 20; ++j)
                    if (pos+j >= off && pos+j < off+512) sector[pos+j-off] = plan[j];
            }
            u32 lba = p->boot_hfs.start_lba+i;
            if (!pass) rc = api->ide_write_sector(p->raw_unit, lba, sector);
            else {
                rc = api->ide_read_sector(p->raw_unit, lba, check);
                if (!rc && !same(check, sector, sizeof(check))) rc = OS32_ERR_IO;
            }
            if (rc) return rc;
        }
        if (crc32_core_final(crc) != map_word(desc+8)) return OS32_ERR_IO;
    }
    return 0;
}

int platform_install_directory_boot(KernelAPI *api, const InstTarget *t,
                                    const u32 *sizes, u8 *scratch, int capacity)
{
    (void)scratch;
    (void)capacity;
    return platform_install_package_boot(api, t, 0, sizes);
}
