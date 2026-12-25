#include "install_geometry.h"
#include "ide_contract.h"
#include "sys/fs/pc98pt.h"

#define HDPREP_SECT          512
#define HDPREP_DUMP_BYTES    64      /* LBA 0 / 1 の先頭を何バイト見せるか */
static u8 hp_lba0[HDPREP_SECT];
static u8 hp_lba1[HDPREP_SECT];
static u8 hp_sect[HDPREP_SECT];
static u8 hp_back[HDPREP_SECT];

static int disk_memeq(const u8 *a, const u8 *b, int n)
{
    int i;
    for (i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static void hp_dump(KernelAPI *api, const char *label, const u8 *b)
{
    int i, nz = 0;

    for (i = 0; i < HDPREP_SECT; i++) if (b[i]) nz++;
    api->kprintf(ATTR_WHITE, "  %s: nonzero=%d sig=%02x%02x\n",
                   label, nz, (u32)b[510], (u32)b[511]);
    for (i = 0; i < HDPREP_DUMP_BYTES; i++) {
        if ((i % 16) == 0) api->kprintf(ATTR_WHITE, "    %03x:", (u32)i);
        api->kprintf(ATTR_WHITE, " %02x", (u32)b[i]);
        if ((i % 16) == 15) api->kprintf(ATTR_WHITE, "%s", "\n");
    }
}

static const char *hp_amode_name(int m)
{
    switch (m) {
    case HDPREP_AMODE_LBA28:   return "lba28";
    case HDPREP_AMODE_CHS_CUR: return "chs-current";
    case HDPREP_AMODE_CHS_DEF: return "chs-default";
    default:                   return "none";
    }
}

int platform_format_info(KernelAPI *api, int unit, unsigned number, unsigned *sectors)
{
    HddGeom hg;
    IdeInfo info;
    PC98PartEntry e;
    if (!number || number > PC98PT_MAX_ENTRIES) return -3;
    if (api->hdd_geom_info(unit, &hg) || api->ide_get_info(unit, &info) ||
        api->ide_read_sector(unit, PC98PT_LBA, hp_sect)) return -1;
    if (pc98pt_get(hp_sect, number - 1, &e) || pc98pt_entry_empty(&e)) return -3;
    unsigned heads = unit < IDE_DRIVES_PER_BANK ? hg.bios_heads : info.heads;
    unsigned spt = unit < IDE_DRIVES_PER_BANK ? hg.bios_spt : info.sectors;
    unsigned long start, len;
    if (pc98pt_entry_range(&e, heads, spt, info.total_sectors, &start, &len)) return -10;
    *sectors = len;
    if (e.sys_id == PC98PT_SID_OS32) return 0;
    unsigned sid = e.sys_id & 127;
    return sid == 0x21 ? 16 : sid == 0x61 ? 32 : -13;
}

int platform_hdprep_select(KernelAPI *api, int requested, int *drive)
{
    int unit = requested == HDPREP_DRIVE_DEFAULT ? HDPREP_DRIVE : requested;
    if ((unsigned)unit >= IDE_MAX_DRIVES) return HDPREP_E_UNSUPPORTED;
    if (!api->ide_drive_present(unit)) return HDPREP_E_NO_HDD;
    *drive = unit;
    return HDPREP_OK;
}

int platform_hdprep_check(KernelAPI *api, int drive, HdprepGeom *geometry)
{
    HddGeom hg;
    int rc;

    IdeInfo info;
    if ((unsigned)drive >= IDE_MAX_DRIVES) return HDPREP_E_UNSUPPORTED;
    if (api->hdd_geom_info(drive, &hg) || api->ide_get_info(drive, &info)) return HDPREP_E_IO;
    platform_install_geometry(drive, &hg, geometry);
    if (!hg.ata_present) return HDPREP_E_IO;
    if (info.phys_sector_size != HDPREP_SECLEN) return HDPREP_E_SECLEN;
    if (info.total_sectors < geometry->ata_total) geometry->ata_total = info.total_sectors;
    if (drive >= IDE_DRIVES_PER_BANK) {
        geometry->cached_table = 1;
        geometry->table_heads = info.heads;
        geometry->table_spt = info.sectors;
    }
    api->kprintf(ATTR_CYAN, "hdprep: target hd%d\n", drive);
    api->kprintf(ATTR_WHITE,
                   "  BIOS (AH=84h): queried=%d valid=%d C/H/S=%u/%u/%u len=%u\n",
                   (int)hg.bios_queried, (int)hg.bios_valid, (u32)hg.bios_cyl,
                   (u32)hg.bios_heads, (u32)hg.bios_spt, (u32)hg.bios_seclen);
    api->kprintf(ATTR_WHITE,
                   "  ATA: present=%d def=%u/%u/%u cur=%u/%u/%u(%s) lba=%d total=%u io=%s\n",
                   (int)hg.ata_present, (u32)hg.ata_def_cyl, (u32)hg.ata_def_heads,
                   (u32)hg.ata_def_spt, (u32)hg.ata_cur_cyl, (u32)hg.ata_cur_heads,
                   (u32)hg.ata_cur_spt, (hg.ata_w53 & 1) ? "valid" : "invalid",
                   (hg.ata_w49 & 0x0200) ? 1 : 0, hg.ata_total,
                   hp_amode_name(hg.addr_mode));

    rc = hdprep_check_geom(geometry);
    if (rc != HDPREP_OK) return rc;

    /* ---- 1. ディスクが空か (LBA 0 / 1 の生の中身も見せる) ---- */
    rc = api->ide_read_sector(drive, 0, hp_lba0);
    if (!rc) rc = api->ide_read_sector(drive, PC98PT_LBA, hp_lba1);
    if (rc) return HDPREP_E_IO;
    hp_dump(api, "LBA 0", hp_lba0);
    hp_dump(api, "LBA 1", hp_lba1);
    return hdprep_check_disk(hp_lba0, hp_lba1);
}

void platform_hdprep_describe(KernelAPI *api, const HdprepPlan *plan)
{
    api->kprintf(ATTR_WHITE,
                   "  area: LBA %u..%u (%u sectors = %u MiB), cyl %u..%u of %u/%u\n",
                   plan->start, plan->start + plan->len - 1UL, plan->len, plan->len / HDPREP_SECTORS_PER_MB,
                   plan->start / plan->cyl_sectors, plan->end_cyl, plan->heads, plan->spt);
    api->kprintf(ATTR_WHITE,
                   "  writes: probe LBA %u, ext2 in the area, partition table LBA 1\n",
                   plan->probe_lba);
}

int platform_hdprep_probe(KernelAPI *api, const HdprepPlan *plan)
{
    int i, rc;

    /* ---- 5. 探り: 予定域の最終セクタへ書いて読み戻す ---- */
    for (i = 0; i < HDPREP_SECT; i++) hp_sect[i] = (u8)(0xA5 ^ i);
    rc = api->ide_write_sector(plan->drive, plan->probe_lba, hp_sect);
    if (rc == 0) rc = api->ide_read_sector(plan->drive, plan->probe_lba, hp_back);
    if (rc != 0 || !disk_memeq(hp_sect, hp_back, HDPREP_SECT)) {
        return HDPREP_E_PROBE;
    }

    return 0;
}

int platform_hdprep_partition(KernelAPI *api, const HdprepPlan *plan)
{
    int rc;

    /* ---- 7. 区画表 → 読み戻し比較 ---- */
    rc = inst_build_pt(hp_sect, plan);
    if (rc != PC98PT_OK) {
        return -1;
    }
    rc = api->ide_write_sector(plan->drive, PC98PT_LBA, hp_sect);
    if (rc == 0) rc = api->ide_read_sector(plan->drive, PC98PT_LBA, hp_back);
    if (rc != 0 || !disk_memeq(hp_sect, hp_back, HDPREP_SECT)) {
        return -1;
    }

    return 0;
}
