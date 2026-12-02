/* PowerMac V1 reservation backend. Keep the approved bytes through the final
 * readback so a preserved entry is checked just as strictly as a changed one. */
#include "install_backend.h"
#include "install_access.h"
#include "install_management.h"
#include "sys/fs/vfs.h"
#include "endian_le.h"
#include "sys/fs/ext2/ext2_layout.h"
#include "sys/fs/ext2/ext2_priv.h"
#include "install_apm.h"
#include "hdprep_plan_contract.h"
#include "apm.h"
#include "ide_contract.h"
#include "ext2_medium_contract.h"
#include "sys/fs/ext2/ext2.h"
#include "kmalloc.h"
#include "kstring.h"
#include "lib/crc32_core.inc"

struct approved_table {
    u8 (*sector)[512];
    u32 count, changed[4], nchanged;
    u32 expected_blocks;
};
static struct approved_table tables[IDE_MAX_DRIVES];
static u32 word(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static int present(int unit)
{
    return (unsigned)unit < IDE_MAX_DRIVES && dev_raw_disk(unit);
}

static int capacity(int unit, u32 *size)
{
    IdeInfo info;
    if (!present(unit) || dev_block_ioctl(dev_raw_disk(unit), DEV_BLOCK_INFO, &info) || info.phys_sector_size != 512)
        return OS32_ERR_INVAL;
    *size = info.total_sectors;
    return 0;
}

static int identify(u32 unit, struct install_identity *id)
{
    struct dev_identify id_data;
    if (dev_block_ioctl(dev_raw_disk(unit), DEV_BLOCK_IDENTIFY, &id_data) ||
        id_data.info.phys_sector_size != 512) return OS32_ERR_IO;
    *id = (struct install_identity){
        crc32_core_final(crc32_core_update(CRC32_INIT, id_data.serial, sizeof(id_data.serial))),
        id_data.info.total_sectors, id_data.info.phys_sector_size, 0
    };
    return 0;
}

static int read_one(u32 unit, u32 lba, void *dst)
{
    struct dev_one one = {lba, dst, 0};
    Device *d = dev_raw_disk(unit);
    return d ? dev_block_ioctl(d, DEV_BLOCK_READ_ONE, &one) : IDE_ERR_NO_DRIVE;
}

static int write_many(u32 unit, u32 lba, u32 count, const void *src)
{
    Device *d = dev_raw_disk(unit);
    return d ? d->blk_write_u32(d, lba, count, src) : IDE_ERR_NO_DRIVE;
}

static int flush(u32 unit)
{
    Device *d = dev_raw_disk(unit);
    return d ? dev_block_ioctl(d, DEV_BLOCK_FLUSH, 0) : IDE_ERR_NO_DRIVE;
}

static int range_ok(int unit, u32 lba, u32 count)
{
    struct dev_range r = {lba, count};
    return dev_block_ioctl(dev_raw_disk(unit), DEV_BLOCK_RANGE, &r) == 1;
}

static const InstallPlanPartitionV1 *partition(const InstallPlanV1 *p, u32 i)
{
    if (i == p->map.entry) return &p->map;
    if (i == p->boot_hfs.entry) return &p->boot_hfs;
    if (i == p->root_ext2.entry) return &p->root_ext2;
    return 0;
}

static int blank_media(const InstallPlanV1 *p, int retry)
{
    Device *parent = dev_raw_disk(p->raw_unit);
    if (!parent) return IDE_ERR_NO_DRIVE;
    const u32 chunk = 32;
    u8 *block = kmalloc(chunk * 512);
    if (!block) return OS32_ERR_NOSPC;
    int rc = 0;
    for (u32 i = 0; !rc && i < p->capacity;) {
        u32 n = p->capacity-i < chunk ? p->capacity-i : chunk;
        rc = parent->blk_read_u32(parent, i, n, block);
        for (u32 j = 0; !rc && j < n; ++j) {
            u32 lba = i+j;
            if (retry && ((lba >= p->root_ext2.start_lba && lba-p->root_ext2.start_lba < p->root_ext2.sectors) ||
                          (lba >= p->boot_hfs.start_lba && lba-p->boot_hfs.start_lba < p->boot_hfs.sectors)))
                continue;
            for (unsigned k = 0; k < 512; ++k)
                if (block[j*512+k]) { rc = OS32_ERR_INVAL; break; }
        }
        i += n;
    }
    kfree(block);
    return rc;
}

static int approve_entry(struct approved_table *t, const InstallPlanV1 *p, u32 i, int fresh)
{
    u8 *s = t->sector[i];
    const InstallPlanPartitionV1 *part = partition(p, i);
    if (!fresh) {
        u32 start = word(s+8), len = word(s+12);
        if (s[0] != 'P' || s[1] != 'M' || word(s+4) != t->count-1 ||
            !s[48] || !start || !len || start >= p->capacity || len > p->capacity-start)
            return OS32_ERR_INVAL;
        for (u32 j = 1; j < i; ++j) {
            u32 old = word(t->sector[j]+8), length = word(t->sector[j]+12);
            if (old < start+len && start < old+length) return OS32_ERR_INVAL;
        }
        if (!part) return kstrncmp((char *)s+48, pm_types[0], 32) ? 0 : OS32_ERR_INVAL;
        if (start != part->start_lba || len != part->sectors) return OS32_ERR_INVAL;
        if (!kstrncmp((char *)s+48, pm_types[part->type-1], 32)) return 0;
        if (part == &p->map || kstrncmp((char *)s+48, "Apple_Free", 32))
            return OS32_ERR_INVAL;
    }
    if (!part) return OS32_ERR_INVAL;
    pm_apm_entry(s, t->count-1, part);
    t->changed[t->nchanged++] = i;
    return 0;
}

static int validate(const InstallPlanV1 *p, int replace, int retry, u32 *changed)
{
    struct install_identity id;
    int rc = identify(p->raw_unit, &id);
    if (rc) return rc;
    if (id.capacity != p->capacity || id.serial_crc != p->serial_crc ||
        p->map.entry != 1 || p->original_table_sectors > PM_APM_MAX_ENTRIES+1 ||
        !range_ok(p->raw_unit, 0, p->capacity)) return OS32_ERR_INVAL;
    if (replace) {
        for (int unit = 0; unit < IDE_MAX_DRIVES; ++unit)
            if ((u32)unit != p->raw_unit && present(unit)) return OS32_ERR_BUSY;
        if (vfs_dev_mount_count(p->raw_unit)) return OS32_ERR_BUSY;
        if (p->original_table_sectors != 4 || p->capacity <= PM_ROOT_START)
            return OS32_ERR_INVAL;
        u32 root = p->capacity - PM_ROOT_START;
        u32 maximum = HDPREP_MAX_MB * HDPREP_SECTORS_PER_MB;
        if (root > maximum) root = maximum;
        if (root < HDPREP_MIN_MB * HDPREP_SECTORS_PER_MB || p->root_ext2.sectors != root)
            return OS32_ERR_INVAL;
    }
    Ext2Layout layout;
    u32 sectors = p->root_ext2.sectors;
    if (sectors > EXT2L_MAX_SECTORS(EXT2_MAX_GROUPS)) sectors = EXT2L_MAX_SECTORS(EXT2_MAX_GROUPS);
    if (ext2_layout_plan(sectors, EXT2_MAX_GROUPS, &layout) != EXT2L_OK)
        return OS32_ERR_INVAL;
    struct approved_table *t = &tables[p->raw_unit];
    if (t->sector) kfree(t->sector);
    *t = (struct approved_table){0};
    int fresh = replace || p->original_table_sectors == 2;
    if (fresh && (p->map.sectors != PM_MAP_SECTORS || p->boot_hfs.entry != 2 ||
                  p->boot_hfs.start_lba != PM_HFS_START || p->boot_hfs.sectors != PM_HFS_SECTORS ||
                  p->root_ext2.start_lba != PM_ROOT_START || p->root_ext2.entry != 3))
        return OS32_ERR_INVAL;
    t->count = fresh ? 4 : p->original_table_sectors;
    if (p->boot_hfs.entry >= t->count || p->root_ext2.entry >= t->count ||
        t->count-1 > p->map.sectors || p->lba0_sectors != (u32)fresh)
        return OS32_ERR_INVAL;
    t->sector = kmalloc(t->count * 512);
    if (!t->sector) return OS32_ERR_NOSPC;
    u32 crc = CRC32_INIT;
    for (u32 i = 0; i < p->original_table_sectors; ++i) {
        if (read_one(p->raw_unit, i, t->sector[i])) return OS32_ERR_IO;
        crc = crc32_core_update(crc, t->sector[i], 512);
    }
    if (crc32_core_final(crc) != p->original_table_crc) return OS32_ERR_INVAL;
    u8 *ddr = t->sector[0];
    if (fresh) {
        if (!replace) {
            rc = blank_media(p, retry);
            if (rc) return rc;
        }
        pm_apm_header(ddr, p->capacity);
        t->changed[t->nchanged++] = 0;
    } else if (ddr[0] != 'E' || ddr[1] != 'R' || ddr[2] != 2 || ddr[3] ||
               word(ddr+4) != p->capacity) return OS32_ERR_INVAL;
    for (u32 i = 1; i < t->count; ++i) {
        rc = approve_entry(t, p, i, fresh);
        if (rc) return rc;
    }
    t->expected_blocks = layout.total_blocks;
    *changed = t->nchanged;
    return 0;
}

static int changed_lba(const InstallPlanV1 *p, u32 index, u32 *out)
{
    struct approved_table *t = &tables[p->raw_unit];
    if (index >= t->nchanged) return OS32_ERR_INVAL;
    *out = t->changed[index];
    return 0;
}

static int check_table(const InstallPlanV1 *p, u32 lba, u32 count, const void *buf)
{
    struct approved_table *t = &tables[p->raw_unit];
    if (lba >= t->count || count > t->count-lba ||
        memcmp(t->sector[lba], buf, count * 512)) return OS32_ERR_INVAL;
    return 0;
}

static int verify(const InstallPlanV1 *p)
{
    struct install_identity id;
    int rc = identify(p->raw_unit, &id);
    if (rc) return rc;
    if (id.serial_crc != p->serial_crc || id.capacity != p->capacity)
        return OS32_ERR_STALE;
    u8 s[512];
    for (u32 i = 0; i < tables[p->raw_unit].count; ++i) {
        if (read_one(p->raw_unit, i, s)) return OS32_ERR_IO;
        if (check_table(p, i, 1, s)) return OS32_ERR_INVAL;
    }
    if (p->root_ext2.sectors <= EXT2_SUPER_LBA ||
        read_one(p->raw_unit, p->root_ext2.start_lba+EXT2_SUPER_LBA, s))
        return OS32_ERR_IO;
    if (le16_rd(s + EXT2_SB_MAGIC_OFF) != EXT2_SUPER_MAGIC ||
        le32_rd(s + EXT2_SB_LOG_BLOCK_SIZE_OFF) != 0 ||
        le32_rd(s + EXT2_SB_BLOCKS_COUNT_OFF) != tables[p->raw_unit].expected_blocks)
        return OS32_ERR_INVAL;
    return 0;
}

static int rescan(const InstallPlanV1 *p, u32 generation)
{
    int rc = verify(p);
    return rc ? rc : pm_install_bind(p, generation);
}

static int find_part(int unit, u32 *start, u32 *len)
{
    (void)unit; (void)start; (void)len;
    return EXT2_ERR_INVAL;
}

static Device *format_device(int unit)
{
    u32 size;
    return capacity(unit, &size) ? 0 : dev_raw_disk(unit);
}

static const struct ext2_medium_ops ops = {
    .present = present, .total_sectors = capacity, .find_part = find_part,
    .range_ok = range_ok, .dev = format_device, .after_write = ext2_read_cache_reset, .min_lba = 1
};

void pm_format_register(void)
{
    ext2_medium_register(EXT2_MEDIUM_HD, &ops);
}

static int format_error(int rc)
{
    switch (rc) {
    case 0: return 0;
    case OS32_ERR_FULL:
    case OS32_ERR_BUSY: return EXT2_ERR_BUSY;
    case OS32_ERR_INVAL: return EXT2_ERR_INVAL;
    case OS32_ERR_NOSPC: return EXT2_ERR_NOSPC;
    default: return EXT2_ERR_IO;
    }
}

static int existing_plan(int unit, InstallPlanV1 *p)
{
    struct install_identity id;
    if (identify(unit, &id)) return EXT2_ERR_IO;
    u8 s[512];
    if (read_one(unit, 0, s)) return EXT2_ERR_IO;
    if (s[0] != 'E' || s[1] != 'R' || s[2] != 2 || s[3] ||
        word(s+4) != id.capacity || id.capacity < 2) return EXT2_ERR_INVAL;
    *p = (InstallPlanV1){.version = 1, .size = sizeof(*p), .sector_bytes = 512,
                         .raw_unit = unit, .capacity = id.capacity, .serial_crc = id.serial_crc};
    u32 crc = crc32_core_update(CRC32_INIT, s, sizeof(s));
    struct pm_partition seen[PM_APM_MAX_ENTRIES];
    InstallPlanPartitionV1 *parts[] = {&p->map, &p->boot_hfs, &p->root_ext2};
    u32 count = 1;
    int ambiguous = 0;
    for (u32 i = 0; i < count; ++i) {
        if (read_one(unit, i+1, s)) return EXT2_ERR_IO;
        crc = crc32_core_update(crc, s, sizeof(s));
        if (!i) count = word(s+4);
        if (!count || count > PM_APM_MAX_ENTRIES || count >= id.capacity ||
            s[0] != 'P' || s[1] != 'M' || !s[48] || word(s+4) != count)
            return EXT2_ERR_INVAL;
        u32 start = word(s+8), len = word(s+12);
        if (!start || !len || start >= id.capacity || len > id.capacity-start)
            return EXT2_ERR_INVAL;
        for (u32 j = 0; j < i; ++j)
            if (start < seen[j].start + seen[j].sectors && seen[j].start < start + len)
                return EXT2_ERR_INVAL;
        seen[i] = (struct pm_partition){start, len};
        int map = !kstrncmp((char *)s+48, pm_types[0], 32);
        if (map != (i == 0) || (map && (start != 1 || len < count))) return EXT2_ERR_INVAL;
        for (unsigned j = 0; j < 3; ++j) {
            if (kstrncmp((char *)s+48, pm_types[j], 32)) continue;
            if (parts[j]->entry) ambiguous = 1;
            *parts[j] = (InstallPlanPartitionV1){i+1, start, len, j+1};
        }
    }
    p->original_table_crc = crc32_core_final(crc);
    p->original_table_sectors = count+1;
    return ambiguous || !p->boot_hfs.entry || !p->root_ext2.entry ? EXT2_ERR_NOPART : 0;
}

static int format_reserved(int drv, InstallPlanPartitionV1 root, u32 sectors)
{
    struct install_access access;
    int rc = format_error(install_format_begin(&access, drv, root.start_lba, root.sectors));
    if (!rc) {
        rc = ext2_format_range(&ops, drv, root.start_lba, root.sectors, sectors, &access);
        int finish = install_format_finish(&access, rc);
        if (finish != rc) rc = format_error(finish);
    }
    return rc;
}

int platform_install_format_hd(int drv, u32 sectors)
{
    if (!present(drv)) return EXT2_ERR_IO;
    if (vfs_dev_mount_count(drv) > 0) return EXT2_ERR_BUSY;
    InstallPlanPartitionV1 root;
    int owned;
    enum install_state state = install_format_state(drv, &owned, &root);
    if (owned) {
        if (sectors != root.sectors) return EXT2_ERR_INVAL;
        return format_reserved(drv, root, sectors);
    }
    if (state != AVAILABLE && state != RAW_ONLY) return EXT2_ERR_BUSY;
    InstallPlanV1 plan;
    int rc = existing_plan(drv, &plan);
    if (rc) return rc;
    root = plan.root_ext2;
    if (!range_ok(drv, root.start_lba, root.sectors)) return EXT2_ERR_INVAL;
    if (sectors > root.sectors) sectors = root.sectors;
    const u32 group_limit = EXT2L_MAX_SECTORS(EXT2_MAX_GROUPS);
    if (sectors > group_limit) sectors = group_limit;
    Ext2Layout layout;
    if (ext2_layout_plan(sectors, EXT2_MAX_GROUPS, &layout)) return EXT2_ERR_NOSPC;
    u32 handle;
    rc = install_begin(&plan, &handle);
    if (rc) return format_error(rc);
    rc = format_reserved(drv, root, sectors);
    if (!rc) {
        tables[drv].expected_blocks = layout.total_blocks;
        rc = format_error(install_rescan(handle));
        /* A failed rescan has already restored and consumed the handle. */
        if (rc) handle = 0;
    }
    if (!rc) rc = format_error(install_end(handle, OS32_INSTALL_END_COMMIT));
    if (!rc) {
        pm_format_publish(drv, handle);
    } else if (handle) {
        int recovery = install_end(handle, OS32_INSTALL_END_ABORT);
        if (recovery && recovery != OS32_ERR_STALE) return format_error(recovery);
    }
    return rc;
}

const struct install_medium *platform_install_medium(void)
{
    static const struct install_medium ops = {
        .requires_raw_reservation = 1, .is_view = pm_install_is_view,
        .identify = identify, .validate = validate, .changed_lba = changed_lba,
        .check_table = check_table, .view_unit = pm_install_view_unit,
        .resolve = pm_install_resolve, .read = read_one, .write = write_many,
        .drain = flush, .sync = flush, .rescan = rescan,
        .verify = verify, .invalidate = pm_install_invalidate, .publish = pm_install_publish
    };
    return &ops;
}
