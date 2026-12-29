#include "msg_inst.h"
#include "msg/os32_msg.h"
#include "userland/system/inst_hdd.h"
#include "../../../sdk/include/stat32.h"
#include "sys/fs/pc98pt.h"
#include "install_geometry.h"

#include "sys/include/ide_contract.h"
#include "sys/include/platform_install_boot.h"

int platform_install_identify(KernelAPI *api)
{
    static IdeInfo info;

    /* IDEの初期化とディスク情報の取得 (表示用。判定は hdd_geom_info) */
    api->kprintf(KLOG_ATTR, "%s", os32_msg(M_INST_IDE));
    api->ide_init();

    if (!api->ide_drive_present(INST_DRIVE)) {
        api->kprintf(0x4F, "%s", os32_msg(M_INST_NO_MASTER));
        return -1;
    }

    if (api->ide_identify(INST_DRIVE, &info) != 0) {
        api->kprintf(0x4F, "%s", os32_msg(M_INST_IDENTIFY));
        return -1;
    }

    api->kprintf(ATTR_WHITE, os32_msg(M_INST_TARGET), info.model);
    api->kprintf(ATTR_WHITE, "Size: %u MB (%u sectors)\n", info.size_mb, info.total_sectors);

    return 0;
}

#define IH_SECT 512

static u8 ih_lba0[IH_SECT];
static u8 ih_lba1[IH_SECT];
static u8 ih_sect[IH_SECT];
static u8 ih_back[IH_SECT];

static int ih_memeq(const u8 *a, const u8 *b, int n)
{
    int i;
    for (i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

/* 書く前に断る (umount も呼んでいないので「何も書いていない」と言える) */
static void target_refuse(KernelAPI *api, int code)
{
    inst_hdd_refused(api, inst_reason(code), code);
}

/* 他の OS の区画・起動域がある: そのままでは入れない。置き換えには y の後に ERASE が要る */
static void ih_foreign_hint(KernelAPI *api)
{
    api->kprintf(ATTR_YELLOW, "%s",
                 os32_msg(M_INST_FOREIGN_HINT));
}

/* 区画表を直さずに作り直すときの案内 (ゲストの外の手当て。ゲストでは ERASE) */
static void ih_host_hint(KernelAPI *api)
{
    api->kprintf(ATTR_YELLOW, "%s",
                 os32_msg(M_INST_REPAIR));
}

/* 1 セクタを書いて読み戻して比べる */
static int ih_write_verify(KernelAPI *api, int drive, u32 lba, const u8 *buf)
{
    int rc = api->ide_write_sector(drive, lba, buf);
    if (rc == 0) rc = api->ide_read_sector(drive, lba, ih_back);
    if (rc != 0) return rc;
    return ih_memeq(buf, ih_back, IH_SECT) ? 0 : -1;
}

static int stage2_other_layout(int root, unsigned long heads, unsigned long spt)
{
    const u32 end = INST_LOADER_LBA + INST_LOADER_MAX / IH_SECT;
    unsigned long start, len;
    for (int i = 0; i < PC98PT_MAX_ENTRIES; i++) {
        PC98PartEntry entry;
        if (i == root) continue;
        if (pc98pt_get(ih_lba1, i, &entry) != PC98PT_OK) return -1;
        if (pc98pt_entry_empty(&entry)) continue;
        if (pc98pt_entry_range(&entry, heads, spt, 0, &start, &len) != PC98PT_OK)
            return -1;
        if (start < end && start + len > INST_LOADER_LBA)
            return -1;
    }
    return 0;
}

static int stage2_fd_layout(KernelAPI *api, const IdeInfo *info)
{
    HddGeom hg;
    unsigned long start, len;
    int root;

    /* 救済 FD が測った BIOS 幾何だけで区画の範囲を判定する。 */
    if (api->hdd_geom_info(INST_DRIVE, &hg) || !hg.bios_queried || !hg.bios_valid ||
        hg.bios_seclen != IH_SECT || !hg.bios_cyl || !hg.bios_heads || !hg.bios_spt) {
        api->kprintf(ATTR_RED, "%s", os32_msg(M_INST_BIOS));
        return -1;
    }
    if (api->ide_read_sector(INST_DRIVE, 0, ih_lba0) ||
        !ih_memeq(ih_lba0 + INST_IPL_OFF_ID, (const u8 *)"IPL1", 4) ||
        ih_lba0[INST_IPL_OFF_DA] != hg.bios_da ||
        ih_lba0[510] != 0x55 || ih_lba0[511] != 0xAA) {
        api->kprintf(ATTR_RED, "%s", os32_msg(M_INST_BAD_IPL));
        return -1;
    }
    if (ih_lba0[INST_IPL_OFF_HEADS] != hg.bios_heads ||
        ih_lba0[INST_IPL_OFF_SPT] != hg.bios_spt) {
        inst_print(api->kprintf, ATTR_RED, M_INST_MISMATCH,
                     ih_lba0[INST_IPL_OFF_HEADS], ih_lba0[INST_IPL_OFF_SPT],
                     hg.bios_heads, hg.bios_spt);
        return -1;
    }
    if (api->ide_read_sector(INST_DRIVE, PC98PT_LBA, ih_lba1) != 0 ||
        pc98pt_find_os32(ih_lba1, hg.bios_heads, hg.bios_spt,
                         info->total_sectors, &root, &start, &len) != PC98PT_OK ||
        start < INST_LOADER_LBA + INST_LOADER_MAX / IH_SECT)
        return -1;
    return stage2_other_layout(root, hg.bios_heads, hg.bios_spt);
}

static int stage2_hdd_layout(KernelAPI *api, u32 total)
{
    const u32 end = INST_LOADER_LBA + INST_LOADER_MAX / IH_SECT;
    u32 base;
    HddGeom hg;
    unsigned long heads, spt, start, len;
    int root;

    if (api->hd0_root_lba(&base) != 0 ||
        base < end || base >= total ||
        api->hdd_geom_info(INST_DRIVE, &hg) ||
        api->ide_read_sector(INST_DRIVE, PC98PT_LBA, ih_lba1))
        return -1;

    /* bootinfo_part_geom と同じく BIOS 優先。無ければマウント時と同じ
     * DEV_BLOCK_INFO の既定幾何を使い、先頭の OS32 項目も実際の / と照合する。 */
    if (hg.bios_queried && hg.bios_valid) {
        heads = hg.bios_heads;
        spt = hg.bios_spt;
    } else {
        IdeInfo cached;
        if (api->ide_get_info(INST_DRIVE, &cached)) return -1;
        heads = cached.heads;
        spt = cached.sectors;
    }
    if (pc98pt_find_os32(ih_lba1, heads, spt, total, &root, &start, &len) != PC98PT_OK ||
        start != base)
        return -1;

    return stage2_other_layout(root, heads, spt);
}

static int stage2_target(KernelAPI *api, int drive, int hdd, Stage2Area *area)
{
    IdeInfo *info = &area->info;
    if (api->ide_write_sectors(INST_DRIVE, 0, 0, NULL) != 0) return -1;

    /* 稼働中のルートの IDE を初期化し直さない。 */
    if (!hdd) api->ide_init();
    if (!api->ide_drive_present(INST_DRIVE) ||
        api->ide_identify(INST_DRIVE, info) != 0 || !info->serial[0] ||
        info->phys_sector_size != IH_SECT || !info->total_sectors)
        return -1;
    if (hdd) {
        if (stage2_hdd_layout(api, info->total_sectors)) return -1;
    } else if (stage2_fd_layout(api, info)) return -1;
    area->bytes = INST_LOADER_MAX;
    const char range[] = "2..17";
    for (unsigned i = 0; i < sizeof(range); i++) area->range[i] = range[i];
    return 0;
}

static int stage2_disk(KernelAPI *api, const Stage2Area *area, u32 off, u8 *data, u32 n, int write)
{
    for (u32 i = 0; i < n; i += IH_SECT) {
        u32 lba = INST_LOADER_LBA + (off + i) / IH_SECT;
        if (write ? ih_write_verify(api, area->drive, lba, data + i)
                  : api->ide_read_sector(area->drive, lba, data + i)) return -1;
    }
    return 0;
}

static u8 loader[INST_LOADER_MAX];

static int stage2_open(KernelAPI *api, const Stage2Area *area, const char *path)
{
    u32 size = area->bytes;
    OS32_Stat64 st;
    if (os32_stat32(api, path, &st) != 0 || (st.st_mode & OS_S_IFMT) != OS_S_IFREG ||
        !st.st_size_lo || st.st_size_lo > size)
        return -1;
    int fd = api->sys_open(path, KAPI_O_RDONLY);
    if (fd < 0) return -1;
    int n = api->sys_read(fd, loader, st.st_size_lo);
    /* 配信元が stat と open の間に伸びた場合、先頭だけを採用しない。 */
    if (api->sys_lseek(fd, 0, SEEK_END) != (int)st.st_size_lo) n = -1;
    api->sys_close(fd);
    if (n < 0 || (u32)n != st.st_size_lo) return -1;
    for (u32 i = st.st_size_lo; i < size; i++) loader[i] = 0;
    return 0;
}

static int stage2_next(KernelAPI *api, const Stage2Area *area, u32 off, u8 *buf, u32 n)
{
    for (u32 i = 0; i < n; i++) buf[i] = loader[off+i];
    return 0;
}

static void stage2_close(KernelAPI *api) {}

int platform_install_stage2(KernelAPI *api, int drive, int restore, const char *image,
                            const Stage2Confirm *confirm)
{
    static const Stage2Ops ops = {
        "fd0", SRC_LOADER_H, stage2_target, stage2_disk, stage2_open, stage2_next, stage2_close
    };
    if (drive != INST_DRIVE) {
        api->kprintf(ATTR_RED, "%s", os32_msg(M_INST_HD0_ONLY));
        return 1;
    }
    return inst_stage2(api, &ops, drive, restore, image, confirm);
}

/* LBA 0 と LBA 1 の要約 (写真で何が入っていたか分かるように、区画の項目は
 * mid・sid・名前・開始と終了の C/H/S を生のまま、範囲は BIOS 幾何で) */
static void ih_show_disk(KernelAPI *api, const InstTarget *t, u32 total)
{
    PC98PartEntry e;
    unsigned long st, ln;
    char name[PC98PT_NAME_LEN + 1];
    int i, k, used, rc;

    api->kprintf(ATTR_WHITE,
                 "  hd0 LBA 0: first bytes %02x %02x %02x %02x, boot signature 55AA: %s\n",
                 (u32)ih_lba0[0], (u32)ih_lba0[1], (u32)ih_lba0[2], (u32)ih_lba0[3],
                 (ih_lba0[510] == 0x55 && ih_lba0[511] == 0xAA) ? "yes" : "no");
    used = pc98pt_count_used(ih_lba1);
    api->kprintf(ATTR_WHITE, "  hd0 LBA 1 (partition table): %d entr%s\n",
                 used, used == 1 ? "y" : "ies");
    for (i = 0; i < PC98PT_MAX_ENTRIES; i++) {
        (void)pc98pt_get(ih_lba1, i, &e);
        if (pc98pt_entry_empty(&e)) continue;
        for (k = 0; k < PC98PT_NAME_LEN; k++) {
            u8 c = ih_lba1[i * PC98PT_ENTRY_SIZE + PC98PT_OFF_NAME + k];
            name[k] = (c >= 0x20 && c <= 0x7E) ? (char)c : '.';
        }
        name[PC98PT_NAME_LEN] = '\0';
        api->kprintf(ATTR_WHITE, "    #%d mid %02x sid %02x name \"%s\"\n",
                     i, (u32)e.bootable, (u32)e.sys_id, name);
        api->kprintf(ATTR_WHITE,
                     "       cyl %u..%u (start C/H/S %u/%u/%u, end C/H/S %u/%u/%u)\n",
                     (u32)e.start_cyl, (u32)e.end_cyl,
                     (u32)e.start_cyl, (u32)e.start_head, (u32)e.start_sector,
                     (u32)e.end_cyl, (u32)e.end_head, (u32)e.end_sector);
        rc = pc98pt_entry_range(&e, t->plan.heads, t->plan.spt, total, &st, &ln);
        if (rc == PC98PT_OK)
            api->kprintf(ATTR_WHITE, "       LBA %u, %u sectors (%u MB)\n",
                         (u32)st, (u32)ln, (u32)(ln / HDPREP_SECTORS_PER_MB));
        else
            inst_print(api->kprintf, ATTR_WHITE, M_INST_RANGE,
                         (u32)t->plan.heads, (u32)t->plan.spt, rc);
    }
}

/* 断る理由のうち、ERASE で表を置き換えられるもの */
static int ih_erasable(int code)
{
    return code == INST_E_FOREIGN || code == INST_E_MULTI || code == HDPREP_E_MBR_SIG ||
           code == INST_E_BROKEN || code == INST_E_START;
}

int platform_install_target(KernelAPI *api, InstTarget *t)
{
    HddGeom hg;
    HdprepGeom geometry;
    int rc;

    t->plan.drive = INST_DRIVE;
    /* Zero sectors queries authorization without touching the device. Refuse
     * before umount/sync, ERASE, formatting or any installer file writes. */
    if (api->ide_write_sectors(t->plan.drive, 0, 0, NULL) != 0) {
        api->kprintf(ATTR_RED, "%s",
                     os32_msg(M_INST_AUTHORIZE_CUI));
        return -1;
    }

    rc = api->hdd_geom_info(t->plan.drive, &hg);
    if (rc != 0) {
        api->kprintf(ATTR_RED, "  hdd_geom_info(hd0) = %d\n", rc);
        target_refuse(api, INST_E_GEOM);
        return INST_E_GEOM;
    }
    platform_install_geometry(t->plan.drive, &hg, &geometry);
    api->kprintf(ATTR_WHITE,
                 "  hd0 BIOS (AH=84h): valid=%d C/H/S=%u/%u/%u len=%u\n",
                 (int)hg.bios_valid, (u32)hg.bios_cyl, (u32)hg.bios_heads,
                 (u32)hg.bios_spt, (u32)hg.bios_seclen);
    api->kprintf(ATTR_WHITE, "  hd0 ATA: present=%d total=%u sectors (%u MB) io=%d\n",
                 (int)hg.ata_present, hg.ata_total,
                 hg.ata_total / HDPREP_SECTORS_PER_MB, (int)hg.addr_mode);

    rc = hdprep_check_geom(&geometry);
    if (rc != HDPREP_OK) { target_refuse(api, rc); return rc; }
    rc = hdprep_plan(&geometry, INST_PART_MB, &t->plan);
    if (rc != HDPREP_OK) { target_refuse(api, rc); return rc; }

    rc = api->ide_read_sector(t->plan.drive, 0, ih_lba0);
    if (rc == 0) rc = api->ide_read_sector(t->plan.drive, PC98PT_LBA, ih_lba1);
    if (rc != 0) {
        api->kprintf(ATTR_RED,
                     os32_msg(M_INST_READ_TABLE), rc);
        return rc < 0 ? rc : INST_E_ARG;
    }
    int root_index;
    t->root_number = 0;
    rc = inst_classify(ih_lba0, ih_lba1, t->plan.heads, t->plan.spt,
                       geometry.ata_total, &t->mode);
    if (!rc && t->mode == INST_MODE_RECREATE) {
        HdprepPlan *p = &t->plan;
        if (pc98pt_find_os32(ih_lba1, p->heads, p->spt, p->disk_limit,
                             &root_index, &p->start, &p->len) != PC98PT_OK) {
            rc = pc98pt_count_used(ih_lba1) > 1 ? INST_E_MULTI : INST_E_BROKEN;
        } else {
            t->root_number = root_index + 1;
            p->end_cyl = (p->start + p->len - 1) / p->cyl_sectors;
        }
    }
    if (rc != 0) {
        if (!ih_erasable(rc)) { target_refuse(api, rc); return rc; }
        /* y と ERASE の承認後、format が済んでから表を置き換える。 */
        inst_print(api->kprintf, ATTR_RED, M_INST_UNUSABLE,
                     inst_reason(rc), rc);
        if (rc == INST_E_FOREIGN || rc == INST_E_MULTI || rc == HDPREP_E_MBR_SIG)
            ih_foreign_hint(api);
        else
            ih_host_hint(api);           /* OS32 の項目が中途半端 (開始違い・壊れ) */
        api->kprintf(ATTR_CYAN, "%s", os32_msg(M_INST_CONTENTS));
        ih_show_disk(api, t, geometry.ata_total);
        api->kprintf(ATTR_YELLOW, "%s",
                     os32_msg(M_INST_ERASE_HINT));
        t->erase_description = os32_msg(M_INST_ERASE_FIRST);
        t->erase_needed = 1;
        t->erase_code = rc;
        t->mode = INST_MODE_EMPTY;
    }
    return 0;
}

int platform_install_check_media(KernelAPI *api, const u32 *sizes, u32 kernel_len)
{
    u32 ipl_len = sizes[0], loader_len = sizes[1];
    int rc = inst_check_boot_files(ipl_len, loader_len, kernel_len);
    if (rc != 0) {
        api->kprintf(ATTR_WHITE, "  sizes: IPL %u, loader %u, vmkernel.lz4 %u bytes\n",
                     ipl_len, loader_len, kernel_len);
        target_refuse(api, rc);
        return rc;
    }
    return 0;
}

void inst_hdd_describe(KernelAPI *api, const InstTarget *t)
{
    const HdprepPlan *p = &t->plan;

    api->kprintf(ATTR_CYAN, os32_msg(M_INST_DRIVE),
                 t->erase_needed ? os32_msg(M_INST_REBUILD_TABLE) : inst_mode_name(t->mode));
    api->kprintf(ATTR_WHITE,
                 "  OS32 area: LBA %u..%u (%u MB), cyl %u..%u at %u heads x %u sectors\n",
                 p->start, p->start + p->len - 1UL, p->len / HDPREP_SECTORS_PER_MB,
                 p->start / p->cyl_sectors, p->end_cyl, p->heads, p->spt);
    if (t->mode == INST_MODE_RECREATE) {
        int kept = pc98pt_count_used(ih_lba1) - 1;
        api->kprintf(ATTR_WHITE, "%s", os32_msg(M_INST_KEEP_WRITES));
        if (kept) {
            api->kprintf(ATTR_CYAN, os32_msg(M_INST_KEPT), kept);
            api->kprintf(ATTR_YELLOW, "%s", os32_msg(M_INST_BOOT_MENU));
        }
    } else {
        api->kprintf(ATTR_WHITE, "%s", os32_msg(M_INST_WRITES));
    }
    if (t->erase_needed) {
        inst_print(api->kprintf, ATTR_RED, M_INST_FOREIGN_DISK, inst_reason(t->erase_code), t->erase_code);
        api->kprintf(ATTR_RED, "%s",
                     os32_msg(M_INST_ERASE_AFTER));
    }
    if (t->mode != INST_MODE_EMPTY)
        api->kprintf(ATTR_RED, "%s",
                     os32_msg(M_INST_LOSE));
    if (t->umount[0])
        api->kprintf(ATTR_YELLOW, os32_msg(M_INST_UNMOUNT), t->umount);
}

static int write_boot(KernelAPI *api, const InstTarget *t,
                        const u8 *ipl, u32 ipl_len,
                        const u8 *loader, u32 loader_len)
{
    u32 off, n, i;
    int rc;

    /* 事前検査を通っていること (ここでも範囲を守る) */
    if (inst_check_boot_files(ipl_len, loader_len, 1) != 0 || !ipl || !loader) {
        inst_hdd_incomplete(api, os32_msg(M_INST_FILES), INST_E_ARG);
        return INST_E_ARG;
    }

    /* ---- ローダ → LBA 2〜 (512 B ずつ、端数は 0 で埋める) ---- */
    for (off = 0; off < loader_len; off += IH_SECT) {
        n = loader_len - off;
        if (n > IH_SECT) n = IH_SECT;
        for (i = 0; i < IH_SECT; i++) ih_sect[i] = (i < n) ? loader[off + i] : 0;
        rc = ih_write_verify(api, t->plan.drive, INST_LOADER_LBA + off / IH_SECT, ih_sect);
        if (rc != 0) {
            inst_hdd_incomplete(api, os32_msg(M_INST_WRITE_LOADER), rc);
            return rc < 0 ? rc : -1;
        }
    }

    /* ---- IPL → LBA 0 (BIOS 幾何を [8]/[9] に、末尾 55AA) ---- */
    for (i = 0; i < IH_SECT; i++) ih_sect[i] = (i < ipl_len) ? ipl[i] : 0;
    inst_patch_ipl(ih_sect, t->plan.heads, t->plan.spt);
    rc = ih_write_verify(api, t->plan.drive, 0, ih_sect);
    if (rc != 0) {
        inst_hdd_incomplete(api, os32_msg(M_INST_WRITE_IPL), rc);
        return rc < 0 ? rc : -1;
    }
    api->kprintf(ATTR_GREEN, "  IPL (geometry %u/%u) and loader (%u bytes) written and verified.\n",
                 t->plan.heads, t->plan.spt, loader_len);
    return 0;
}

const char *const platform_boot_paths[] = {SRC_BOOT_HDD, SRC_LOADER_H};
const char *const platform_boot_entries[] = {BOOT_IPL_NAME, BOOT_LOADER_NAME};

int platform_install_package_boot(KernelAPI *api, const InstTarget *t,
                                  const u8 *const *assets, const u32 *sizes)
{
    return write_boot(api, t, assets[0], sizes[0], assets[1], sizes[1]);
}

int platform_install_directory_boot(KernelAPI *api, const InstTarget *t,
                                    const u32 *sizes, u8 *scratch, int capacity)
{
    u8 ipl[INST_IPL_MAX];
    api->kprintf(ATTR_YELLOW, "%s", os32_msg(M_INST_SECTORS));
    for (int i = 0; i < PLATFORM_BOOT_COUNT; i++) {
        int fd = api->sys_open(platform_boot_paths[i], KAPI_O_RDONLY);
        int len = -1;
        if (fd >= 0) {
            len = api->sys_read(fd, scratch, capacity);
            api->sys_close(fd);
        }
        if (len < 0 || (u32)len != sizes[i]) {
            inst_hdd_incomplete(api, i == 0 ? os32_msg(M_INST_READ_IPL) :
                                              os32_msg(M_INST_READ_LOADER), -1);
            return -1;
        }
        if (i == 0) {
            if (sizes[i] > sizeof(ipl)) return INST_E_ARG;
            for (u32 n = 0; n < sizes[i]; n++) ipl[n] = scratch[n];
        }
    }
    return write_boot(api, t, ipl, sizes[0], scratch, sizes[1]);
}
