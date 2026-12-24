#include "pdisk_media.h"
#include "ide_contract.h"
#include "install_apm.h"
#include "platform_install_boot.h"
#include <string.h>
#include <strings.h>

static struct partition_map *map;
static FdiskPart parts[MAX_PARTS];
static FdiskRun runs[MAX_PARTS];

static void fill_gaps(unsigned limit)
{
    struct entry *e;
    uint64_t end = 1;
    LIST_FOREACH(e, &map->base_order, base_entry) {
        unsigned start = e->dpme_pblock_start;
        unsigned stop = start < limit ? start : limit;
        if (end < stop && map->blocks_in_map < map->maximum_in_map)
            create_entry(map, map->blocks_in_map + 1, "", kFreeType, end, stop - end);
        uint64_t next = (uint64_t)start + e->dpme_pblocks;
        if (end < next) end = next;
    }
    if (end < limit && map->blocks_in_map < map->maximum_in_map)
        create_entry(map, map->blocks_in_map + 1, "", kFreeType, end, limit - end);
    renumber_disk_addresses(map);
}

static void refresh(FdiskTable *t)
{
    struct entry *e;
    memset(parts, 0, sizeof parts);
    t->used = map->blocks_in_map;
    t->nruns = 0;
    LIST_FOREACH(e, &map->disk_order, disk_entry) {
        int i = e->disk_address - 1;
        FdiskPart *p = &parts[i];
        p->type = 1;
        p->start = e->dpme_pblock_start;
        p->length = e->dpme_pblocks;
        memcpy(p->label, e->dpme_type, 33);
        p->space = !strcasecmp(p->label, kFreeType);
        p->os32 = !strcmp(p->label, "Apple_UNIX_SVR2");
        p->protected = (i == 1 && !strcmp(p->label, kHFSType)) || (i == 2 && p->os32);
        p->locked = !i || p->space || !strncasecmp(p->label, "Apple_Driver", 12) ||
                    !strcasecmp(p->label, "Apple_Patches") || pdisk_driver(p->start, p->length);
        uint64_t end = (uint64_t)p->start + p->length;
        p->invalid = !p->start || end > t->total;
        for (int j = 0; j < i; j++) {
            FdiskPart *q = &parts[j];
            if (q->start < end && p->start < (uint64_t)q->start + q->length)
                p->invalid = q->invalid = 1;
        }
    }
    LIST_FOREACH(e, &map->base_order, base_entry) {
        FdiskPart *p = &parts[e->disk_address - 1];
        if (!p->space || p->invalid || pdisk_driver(p->start, p->length) ||
            p->start >= t->limit) continue;
        unsigned left = t->limit - p->start;
        runs[t->nruns++] = (FdiskRun){p->start, p->length < left ? p->length : left};
    }
}

int platform_fdisk_open(KernelAPI *api, int requested, FdiskTable *t)
{
    int unit;
    IdeInfo info;
    if (platform_hdprep_select(api, requested, &unit) || api->ide_get_info(unit, &info)) return -1;
    *t = (FdiskTable){.unit = unit, .total = info.total_sectors, .boot = -1,
        .limit = pm_partition_limit(info.total_sectors), .alignment = 1,
        .sectors_per_mib = 2048, .parts = parts, .runs = runs, .format = "Apple partition"};
    map = pdisk_open(api, unit, t->total);
    if (!map) {
        t->readonly = 1;
        t->blank = pdisk_blank;
        if (pdisk_ibm) t->format = "IBM PC";
        return pdisk_error;
    }
    if (map->maximum_in_map > MAX_PARTS) map->maximum_in_map = MAX_PARTS;
    t->count = map->maximum_in_map;
    t->numbered = 1;
    fill_gaps(t->limit);
    refresh(t);
    if (parts[0].invalid || pdisk_driver(1, t->count)) t->readonly = 1;
    return 0;
}

/* Keep pdisk from splitting or coalescing unusable Apple_Free entries. */
static void mask_free(int hide)
{
    struct entry *e;
    LIST_FOREACH(e, &map->base_order, base_entry) {
        FdiskPart *p = &parts[e->disk_address - 1];
        if (hide && p->space && (p->invalid || pdisk_driver(p->start, p->length))) {
            e->dpme_type[32] = e->dpme_type[0];
            e->dpme_type[0] = 0;
        }
        if (!hide && !e->dpme_type[0]) {
            e->dpme_type[0] = e->dpme_type[32];
            e->dpme_type[32] = 0;
        }
    }
}

int platform_fdisk_add(FdiskTable *t, unsigned start, unsigned length, int fat)
{
    if (fat && length < 32 * 2048) return -1;
    const char *type = fat ? (length <= 4193280 ? "DOS_FAT_16" : "DOS_FAT_32") :
                            "Apple_UNIX_SVR2";
    mask_free(1);
    int ok = add_partition_to_map(fat ? "FAT" : "OS32", type, start, length, map);
    mask_free(0);
    refresh(t);
    return ok ? 0 : -1;
}

void platform_fdisk_delete(FdiskTable *t, int index)
{
    mask_free(1);
    delete_partition_from_map(find_entry_by_disk_address(index + 1, map));
    mask_free(0);
    refresh(t);
}

int platform_fdisk_write(KernelAPI *api, FdiskTable *t)
{
    write_partition_map(map);
    free_partition_map(map);
    return pdisk_error;
}
