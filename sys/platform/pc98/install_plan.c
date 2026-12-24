#include "userland/shell/hdprep_plan.h"
#include "sys/fs/pc98pt.h"

int hdprep_check_geom(const HdprepGeom *g)
{
    if (!g) return HDPREP_E_ARG;
    if (!g->ata_present) return HDPREP_E_NO_ATA;
    /* 総数が分からなければ書く範囲の上限が決まらない。ext2_format_at も断るので、
     * 探りを書く前 (計画の段階) で断る (Codex C3) */
    if (g->ata_total == 0) return HDPREP_E_NO_TOTAL;
    if (!g->cached_table && (!g->bios_queried || !g->bios_valid || !g->bios_cyl)) return HDPREP_E_NO_BIOS;
    if (!g->cached_table && g->bios_seclen != HDPREP_SECLEN) return HDPREP_E_SECLEN;
    /* 規則の二重化: bios_valid が立っていても 0 は割り算を壊す */
    if (g->table_heads == 0 || g->table_spt == 0)
        return HDPREP_E_NO_BIOS;
    if (g->table_heads > 255 || g->table_spt > 255) return HDPREP_E_NO_BIOS;
    /* I/O は LBA28 か現在の CHS でだけ書く。既定の CHS はドライブの現在の
     * 変換と一致する保証が無い (F13) */
    if (g->addr_mode != HDPREP_AMODE_LBA28 &&
        g->addr_mode != HDPREP_AMODE_CHS_CUR)
        return HDPREP_E_ADDR;
    return HDPREP_OK;
}

int hdprep_check_disk(const unsigned char *lba0, const unsigned char *lba1)
{
    if (!lba0 || !lba1) return HDPREP_E_ARG;
    /* 区画項目が 1 つでもあれば断る (空のディスク専用、N4)。--force も無い */
    if (pc98pt_count_used(lba1) != 0) return HDPREP_E_PT_USED;
    /* LBA 0 の 55AA = IPL か IBM 形式の MBR がある = 空ではない */
    if (lba0[510] == 0x55 && lba0[511] == 0xAA) return HDPREP_E_MBR_SIG;
    return HDPREP_OK;
}

unsigned long pc98_partition_limit(const HdprepGeom *g, int boot)
{
    unsigned long cyl = g->table_heads * g->table_spt;
    unsigned long limit = boot ? hdprep_disk_limit(g->ata_total, g->table_heads, g->table_spt)
                               : g->ata_total;
    if (boot && !g->cached_table && g->bios_cyl * cyl < limit)
        limit = g->bios_cyl * cyl;
    if (g->addr_mode == HDPREP_AMODE_CHS_CUR) {
        unsigned long chs = g->ata_cur_cyl * g->ata_cur_heads * g->ata_cur_spt;
        if (chs < limit) limit = chs;
    }
    return boot ? limit : pc98pt_os32_limit(limit, cyl);
}

int hdprep_plan(const HdprepGeom *g, unsigned long mb, HdprepPlan *out)
{
    unsigned long cyl, start, limit, room, want, len, ncyl;
    int rc;

    if (!g || !out) return HDPREP_E_ARG;
    rc = hdprep_check_geom(g);
    if (rc != HDPREP_OK) return rc;
    if (mb < HDPREP_MIN_MB || mb > HDPREP_MAX_MB) return HDPREP_E_SIZE;

    out->drive = g->drive;
    out->heads = g->table_heads;
    out->spt = g->table_spt;
    cyl = g->table_heads * g->table_spt;                 /* ≤ 255 × 255 */
    out->cyl_sectors = cyl;

    /* 開始 = 1632 以上の最初のシリンダ境界 */
    start = ((HDPREP_BOOT_RESERVE_LBA + cyl - 1UL) / cyl) * cyl;

    limit = pc98_partition_limit(g, 1);
    out->disk_limit = limit;
    if (limit <= start) return HDPREP_E_TOO_SMALL;
    room = limit - start;

    want = mb * HDPREP_SECTORS_PER_MB;
    if (want > room) want = room;
    ncyl = want / cyl;                                 /* シリンダ単位へ切り下げ */
    len = ncyl * cyl;
    if (len < HDPREP_MIN_MB * HDPREP_SECTORS_PER_MB) return HDPREP_E_TOO_SMALL;

    out->end_cyl = start / cyl + ncyl - 1UL;
    if (out->end_cyl > PC98PT_MAX_CYL) return HDPREP_E_CYL;

    out->start = start;
    out->len = len;
    out->probe_lba = start + len - 1UL;
    return HDPREP_OK;
}

int inst_build_pt(unsigned char *sect, const HdprepPlan *p)
{
    PC98PartEntry e;
    int i, rc;

    if (!sect || !p) return PC98PT_ERR_ARG;
    for (i = 0; i < PC98PT_SECTOR_SIZE; i++) sect[i] = 0;
    rc = pc98pt_make_os32(&e, p->start, p->len, p->heads, p->spt);
    if (rc != PC98PT_OK) return rc;
    return pc98pt_put(sect, 0, &e);
}
