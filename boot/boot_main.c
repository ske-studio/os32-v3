/* ======================================================================== */
/*  BOOT_MAIN.C — HDD新ローダー メインロジック (C言語)                      */
/*                                                                          */
/*  ASM (loader_hdd_new.asm) から呼び出される。                              */
/*  1. PC-98パーティションテーブルからext2パーティションを特定               */
/*  2. ext2から /boot/vmkernel.lz4 を読み込み                               */
/*  3. VK32 v2 の検査 (長さ・範囲・CRC32) + LZ4展開 (vk32_boot.c)          */
/*  4. 正常終了時は呼び出し元ASMに戻り、ASMがカーネルにジャンプ              */
/* ======================================================================== */

#include "boot_defs.h"
#include "../lib/le_internal.h"
#include "../sys/platform/pc98/pc98.h"
#include "pc98pt.h"   /* 区画表の共有部 (sys/fs/pc98pt.c、票 TASK_HDD_INSTALL 段 1-4) */

#define BOOT_ERR_NOT_FOUND (-2)
#define BOOT_ERR_TOO_BIG   (-6)
#define BOOT_ERR_READ      (-3)
#define BOOT_ERR_IMAGE     (-5)

/* ================================================================ */
/*  パーティション検索 (PC-98 区画表: LBA 1、標準配置)               */
/*                                                                  */
/*  CHS → LBA の幾何は IPL から受けた heads / SPT (= インストーラが  */
/*  IPL に焼いた BIOS 幾何。HDD ローダは AH=84h と食い違えば止まる)。 */
/*  **見つからなければ失敗** — 以前は LBA 1088 を仮定して読みに行った */
/*  (票 TASK_HDD_INSTALL 段 1-5)。総数は知らないので 0 (見ない)。     */
/* ================================================================ */
static int find_partition(u32 *out_lba)
{
    u8 pt_buf[PC98PT_SECTOR_SIZE];
    unsigned long start, len;

    boot_read_sector_asm(PC98PT_LBA, pt_buf);
    if (pc98pt_find_os32(pt_buf, param_heads, param_spt, 0,
                         (int *)0, &start, &len) != PC98PT_OK)
        return -1;
    *out_lba = start;
    return 0;
}

/* ================================================================ */
/*  ブート情報域のイメージ欄 (正典 sys/platform/pc98/bootinfo_wire.h、写しは boot_defs.h) */
/* ================================================================ */
static void wr32_low(u32 addr, u32 v)
{
    *(volatile u32 *)addr = v;
}

static void bootinfo_set_image(u32 crc, u32 size)
{
    wr32_low(BOOTINFO_BASE + BI_OFF_IMG_CRC, crc);
    wr32_low(BOOTINFO_BASE + BI_OFF_IMG_SIZE, size);
    /* **最後に**チェック語 — ここまでで止まった欄は無効に見える */
    wr32_low(BOOTINFO_BASE + BI_OFF_IMG_CHECK, crc ^ size ^ BOOTINFO_IMG_KEY);
}

static int load_kernel(const char *path, int rescue)
{
    u32 ino;
    int file_size;
    u8 *file_base;
    u32 length;
    u32 img_crc = 0;
    int rc;

    ino = ext2m_lookup(path);
    if (ino == 0) {
        boot_print_asm(TVRAM_CHAR_BASE + 3 * TVRAM_BPR, "Kernel NOT FOUND!");
        return BOOT_ERR_NOT_FOUND;
    }

    /* 4. 集積域に全量を取得する。 */
    file_size = ext2m_read_file(ino, &file_base, &length);
    if (file_size == EXT2M_ERR_TOO_BIG || file_size == EXT2M_ERR_A20) {
        const char *reason = file_size == EXT2M_ERR_A20 ? "A20" : "size";
        boot_print_asm(TVRAM_CHAR_BASE + 5 * TVRAM_BPR, reason);
        boot_size_error(length, LAYOUT_MEM_BOOT_STAGING_SIZE);
        return BOOT_ERR_TOO_BIG;
    }
    if (file_size <= 0) {
        boot_print_asm(TVRAM_CHAR_BASE + 3 * TVRAM_BPR, "File read FAIL!");
        return BOOT_ERR_READ;
    }

    /* 5. VK32 v2 の検査と展開 (boot/vk32_boot.c)。外れたら画面に出して止まる
     *    (完全長・entry_count・範囲・decoded == raw_size・CRC32、部品 A-4)。 */
    boot_print_asm(TVRAM_CHAR_BASE + 3 * TVRAM_BPR, "Checking + decompressing...");
    if (rescue) {
        if ((u32)file_size < VK32_HEADER_SIZE(1) + 16) return BOOT_ERR_IMAGE;
        u32 size = le_read32(file_base + VK32_OFF_IMAGE_SIZE(1));
        if (size > (u32)file_size - 16) return BOOT_ERR_IMAGE;
        file_size = (int)size;
    }
    rc = vk32_boot(file_base, (u32)file_size, (u8 *)VK32_LOAD_MIN, &img_crc);
    if (rc != VK32_OK) {
        /* 5 行目 (+800)。4 行目 (+640) は ASM が戻り値の表示で上書きする */
        boot_print_asm(TVRAM_CHAR_BASE + 5 * TVRAM_BPR, vk32_strerror(rc));
        return BOOT_ERR_IMAGE;
    }

    /* 6. 起動したイメージの CRC をブート情報域へ (sys/platform/pc98/bootinfo_wire.h の
     *    イメージ欄)。主部は実モードで封じ済み — イメージ欄は自分の
     *    チェック語を**最後に**書く。 */
    bootinfo_set_image(img_crc, (u32)file_size);

    if (rescue)
        wr32_low(BOOTINFO_BASE + BI_OFF_RESCUE_ROOT, LAYOUT_MEM_BOOT_STAGING_BASE + file_size);

    boot_print_asm(TVRAM_CHAR_BASE + 4 * TVRAM_BPR, "Kernel loaded. Booting...");
    return 0;
}

/* ================================================================ */
/*  boot_main — ローダーメイン (ASMから呼ばれる)                     */
/*  戻り値: 0=成功, 負数=エラー                                     */
/* ================================================================ */
int boot_main(void)
{
    u32 part_lba;

    /* 1. パーティション検索 */
    boot_print_asm(TVRAM_CHAR_BASE + TVRAM_BPR, "Finding partition...");
    if (find_partition(&part_lba) != 0) {
        boot_print_asm(TVRAM_CHAR_BASE + 2 * TVRAM_BPR, "No OS32 partition in LBA 1 (PC-98 table)!");
        return BOOT_ERR_NOPART;
    }

    /* 2. ext2初期化 */
    if (ext2m_init(part_lba) != 0) {
        boot_print_asm(TVRAM_CHAR_BASE + 2 * TVRAM_BPR, "ext2 mount FAIL!");
        return -1;
    }

    if (!ext2m_marked) {
        boot_print_asm(TVRAM_CHAR_BASE + 2 * TVRAM_BPR, "Loading vmkernel.lz4...");
        if (!load_kernel("/boot/vmkernel.lz4", 0)) return 0;
    }
    boot_print_asm(TVRAM_CHAR_BASE + 7 * TVRAM_BPR, "Rescue boot");
    return load_kernel("/boot/rescue.img", 1);
}
