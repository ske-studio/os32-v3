#include "install_geometry.h"
#include "ide_contract.h"
#include "sys/fs/pc98pt_edit.h"
#include <string.h>
#include <stdio.h>

static unsigned char sector[512], saved[512];
static FdiskPart parts[PC98PT_MAX_ENTRIES];
static FdiskRun runs[PC98PT_MAX_ENTRIES + 2];

static unsigned little32(const unsigned char *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24;
}

int platform_fdisk_open(KernelAPI *api, int requested, FdiskTable *t)
{
    HddGeom hg;
    HdprepGeom g;
    IdeInfo info;
    int unit, foreign = 0;
    if (platform_hdprep_select(api, requested, &unit) ||
        api->ide_get_info(unit, &info) || api->ide_read_sector(unit, 0, sector))
        return -1;
    *t = (FdiskTable){.unit = unit, .total = info.total_sectors, .boot = -1,
        .sectors_per_mib = 2048, .parts = parts, .runs = runs, .readonly = 1, .format = "IBM PC"};
    enum pc98pt_kind kind = pc98pt_disk_kind(sector, t->total, info.phys_sector_size);
    if (kind == PC98PT_IBM) {
        t->count = 4;
        for (int i = 0; i < 4; i++) {
            unsigned char *p = sector + 446 + i * 16;
            parts[i] = (FdiskPart){.type = p[4], .start = little32(p + 8),
                                   .length = little32(p + 12)};
            snprintf(parts[i].label, sizeof parts[i].label, "%02X", p[4]);
        }
        return 0;
    }
    if (kind == PC98PT_SASI) {
        /* One IDE transfer already contains both 256-byte sectors. */
        memcpy(sector, sector + SASI_SECTOR_BYTES, SASI_SECTOR_BYTES);
        t->sectors_per_mib = 4096;
        t->format = "SASI (256 B)";
        t->heads = info.heads;
        t->spt = info.sectors;
        t->limit = t->total;
        t->count = 256 / PC98PT_ENTRY_SIZE;
    } else {
        if (info.phys_sector_size != HDPREP_SECLEN || api->hdd_geom_info(unit, &hg))
            return -1;
        platform_install_geometry(unit, &hg, &g);
        if (unit >= IDE_DRIVES_PER_BANK) {
            g.cached_table = 1;
            g.table_heads = info.heads;
            g.table_spt = info.sectors;
        }
        /* A clipped or full-size IBM PC table fails the range test above,
         * and its LBA 1 is blank. Never offer that disk as empty. */
        foreign = sector[510] == 0x55 && sector[511] == 0xaa &&
                  memcmp(sector + 4, "IPL1", 4);
        if (g.ata_total > t->total) g.ata_total = t->total;
        if (hdprep_check_geom(&g)) return -1;
        if (api->ide_read_sector(unit, PC98PT_LBA, sector)) return -1;
        memcpy(saved, sector, sizeof saved);
        t->total = g.ata_total;
        t->format = "PC-98";
        t->count = PC98PT_MAX_ENTRIES;
        t->heads = g.table_heads;
        t->spt = g.table_spt;
        t->limit = pc98_partition_limit(&g, 0);
        t->bios = pc98_partition_limit(&g, 1);
        t->readonly = 0;
    }
    if (!t->heads || !t->spt || t->heads > 255 || t->spt > 255) return -1;
    t->alignment = t->heads * t->spt;
    t->bios -= t->bios % t->alignment;
    pc98pt_free_runs(t, sector, HDPREP_BOOT_RESERVE_LBA);
    if (foreign) {
        int used = 0;
        for (int i = 0; i < t->count; i++) used += parts[i].type != 0;
        if (!used) {
            t->readonly = 1;
            t->format = "IBM PC";
        }
    }
    if (t->readonly) t->nruns = 0;
    return 0;
}

int platform_fdisk_add(FdiskTable *t, unsigned start, unsigned length, int fat)
{
    /* The loader takes the first OS32 entry in table order. A bootable one stays
     * first. Only the rear partition gives way to a recreated boot partition. */
    int i = t->boot + 1;
    if (!fat && t->boot >= 0 && start < parts[t->boot].start &&
        !(parts[t->boot].type & (PC98PT_MID_BOOTABLE << 8)))
        i = 0;
    while (i < t->count && parts[i].type) i++;
    if (i == t->count || t->readonly) return -1;
    int secondary = !fat && t->boot >= 0 && i > t->boot;
    unsigned end = secondary ? t->limit : t->split;
    if (start >= t->bios || start > end || length > end - start)
        return FDISK_ERR_LIMIT;
    unsigned mid = PC98PT_MID_BOOTABLE;
    unsigned sid = PC98PT_SID_OS32;
    if (fat) {
        if (length < 32 * 2048) return -1;
        mid = length <= 4193280 ? 0xa1 : 0x20;
        sid = length <= 4193280 ? 0xa1 : 0xe1;
    }
    PC98PartEntry e;
    if (secondary) {
        if (pc98pt_make_ext(&e, start, length, t->heads, t->spt, t->bios, t->limit))
            return -1;
    } else if (pc98pt_make(&e, start, length, t->heads, t->spt, mid, sid,
                           fat ? "FAT" : PC98PT_NAME_OS32)) return -1;
    /* Recreating an identical range and type is a no-op, even when
     * another edit is committed. Preserve the name, IPL and reserved bytes. */
    PC98PartEntry old;
    unsigned long first, len;
    pc98pt_get(saved, i, &old);
    int legacy_mid = secondary && !old.bootable;
    if ((old.bootable == e.bootable || legacy_mid) && old.sys_id == sid &&
        !pc98pt_entry_range(&old, t->heads, t->spt, 0, &first, &len) &&
        first == start && len == length)
        e = old;
    pc98pt_put(sector, i, &e);
    pc98pt_free_runs(t, sector, HDPREP_BOOT_RESERVE_LBA);
    return i;
}

void platform_fdisk_delete(FdiskTable *t, int index)
{
    memset(sector + index * PC98PT_ENTRY_SIZE, 0, PC98PT_ENTRY_SIZE);
    pc98pt_free_runs(t, sector, HDPREP_BOOT_RESERVE_LBA);
}

int platform_fdisk_write(KernelAPI *api, FdiskTable *t)
{
    return api->ide_write_sector(t->unit, PC98PT_LBA, sector);
}
