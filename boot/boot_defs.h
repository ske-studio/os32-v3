/* ======================================================================== */
/*  BOOT_DEFS.H — ブートローダー共通定義                                     */
/*  カーネルヘッダに依存せず、ローダー内で完結する型と定数を定義。            */
/* ======================================================================== */

#ifndef BOOT_DEFS_H
#define BOOT_DEFS_H

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;

#define NULL ((void *)0)

/* ext2 定数 */
#define EXT2_BLOCK_SIZE    1024
#define EXT2_SUPER_MAGIC   0xEF53
#define EXT2_ROOT_INO      2
#define EXT2_FT_DIR        2
#define EXT2_FT_REG_FILE   1
#define EXT2_NDIR_BLOCKS   12
#define EXT2_IND_BLOCK     12
#define EXT2_DIND_BLOCK    13

/* 1KiB 固定のローダ用 ext2 形式。sys/fs/ext2/ext2.h と同名の定数は独立用の写し。 */
#define EXT2_ADDR_PER_BLOCK          (EXT2_BLOCK_SIZE / 4)
#define EXT2_SECTORS_PER_BLOCK       (EXT2_BLOCK_SIZE / BOOTINFO_SECLEN)
#define EXT2_GDT_BLOCK               2
#define EXT2_GROUP_DESC_BYTES        32
#define EXT2_GD_INODE_TABLE_OFF      8
#define EXT2_INODE_BASE_BYTES        128
#define EXT2_SB_MAGIC_OFF            56
#define EXT2_SB_BLOCKS_PER_GROUP_OFF 32
#define EXT2_SB_INODES_PER_GROUP_OFF 40
#define EXT2_SB_INODE_SIZE_OFF       88
#define EXT2_INODE_SIZE_OFF          4
#define EXT2_INODE_BLOCKS_OFF        40
#define EXT2_DIRENT_RECLEN_OFF       4
#define EXT2_DIRENT_NAMELEN_OFF      6
#define EXT2_DIRENT_NAME_OFF         8

/* VK32 ヘッダ (v2、票 TASK_SERIAL_HOSTFS 部品 A-4)
 *
 *   0x00          magic 'VK32'
 *   0x04          header_size = VK32_HEADER_SIZE(n) = 16 + 20n + 8
 *   0x08          version = VK32_VERSION (2)
 *   0x0C          entry_count n (1〜VK32_MAX_ENTRIES)
 *   0x10          entry[n] (16B: load_addr / raw_size / data_offset / compressed_size)
 *   0x10 + 16n    entry_crc[n] (展開後のデータの CRC32)
 *   0x10 + 20n    image_size   (ファイル全体の長さ = 完全長)
 *   0x14 + 20n    image_crc    (ファイル全体の CRC32。**この欄を 0 として**計算)
 *   header_size〜 LZ4 データ
 *
 * CRC32 は IEEE 802.3 (zlib.crc32 と同じ、lib/crc32_core.inc)。
 * 生成は tools/mkvmkernel.py、検査は boot/vk32_boot.c (HDD) と
 * boot/loader_fat_new.asm の pm_vk32_boot (FD)。両者は同じ VK32_ERR_* を返す。
 * **NASM 側の写し** (loader_fat_new.asm の VK32_* / MAX_IMAGE_SIZE の EQU) との
 * 上限と検査結果を hdd_staging で突き合わせる。 */
#define VK32_MAGIC         0x32334B56UL
#define VK32_VERSION       2UL
#define VK32_MAX_ENTRIES   4
#define VK32_COMMON_SIZE   16UL
#define VK32_ENTRY_SIZE    16UL
#define VK32_WORD_BYTES     4UL
#define VK32_TRAILER_BYTES  (2 * VK32_WORD_BYTES)
#define VK32_OFF_HEADER_SIZE 4
#define VK32_OFF_VERSION     8
#define VK32_OFF_ENTRY_COUNT 12
#define VK32_ENTRY_OFF_RAW_SIZE        4
#define VK32_ENTRY_OFF_DATA_OFFSET     8
#define VK32_ENTRY_OFF_COMPRESSED_SIZE 12
#define VK32_HEADER_SIZE(n) (VK32_COMMON_SIZE + (u32)(n) * (VK32_ENTRY_SIZE + VK32_WORD_BYTES) + VK32_TRAILER_BYTES)
#define VK32_OFF_ENTRY_CRC(n) (VK32_COMMON_SIZE + (u32)(n) * VK32_ENTRY_SIZE)
#define VK32_OFF_IMAGE_SIZE(n) (VK32_COMMON_SIZE + (u32)(n) * (VK32_ENTRY_SIZE + VK32_WORD_BYTES))
#define VK32_OFF_IMAGE_CRC(n)  (VK32_OFF_IMAGE_SIZE(n) + VK32_WORD_BYTES)

/* 展開先の帯 [MIN, END)。正典は sys/include/memmap.h。
 * build/boot.mk が共通生成 memmap_layout.h を preinclude する。
 * 上端は固定 paging guard の手前 (MEM_LAYOUT_LOAD_END)。 */
#define VK32_LOAD_MIN      LAYOUT_KERNEL_LOAD_ADDR
#define VK32_LOAD_END      LAYOUT_MEM_LAYOUT_LOAD_END

/* vk32_boot / pm_vk32_boot の戻り値 (0 = 成功)。FD の ASM も同じ番号 */
#define VK32_OK             0
#define VK32_ERR_SIZE      (-1)   /* ファイルが共通部より短い / 上限を超える */
#define VK32_ERR_MAGIC     (-2)
#define VK32_ERR_VERSION   (-3)
#define VK32_ERR_COUNT     (-4)   /* entry_count が 0 か VK32_MAX_ENTRIES 超 */
#define VK32_ERR_HEADER    (-5)   /* header_size が n から決まる値でない / ファイルより長い */
#define VK32_ERR_LENGTH    (-6)   /* image_size != 読んだ長さ (完全長) */
#define VK32_ERR_FILE_CRC  (-7)   /* ファイル全体の CRC32 */
#define VK32_ERR_SRC       (-8)   /* data_offset / compressed_size がファイルの外 */
#define VK32_ERR_DST       (-9)   /* 展開先が帯の外・raw_size 0・エントリ同士の重なり */
#define VK32_ERR_DECODE    (-10)  /* LZ4 の展開に失敗 (入力・出力の境界) */
#define VK32_ERR_RAW_SIZE  (-11)  /* decoded != raw_size */
#define VK32_ERR_ENTRY_CRC (-12)  /* 展開後のデータの CRC32 */
#define VK32_ERR_MIN       (-12)

/* ヘッダ・エントリはバイト列を**オフセットで**読む (vk32_boot.c)。
 * 構造体は旧 v1 の説明用に残さない。 */

/* ブート情報域 (0x7E00) のイメージ欄。**正典は sys/platform/pc98/bootinfo_wire.h**。
 * ローダ (C) はカーネルのヘッダを読まないので写しを持つ。一致は
 * test_vk32_crc.py (旧版 787690e6f03c) が名前ごとに照合する。 */
#define BOOTINFO_BASE          0x7E00UL
#define BI_OFF_IMG_CRC         0x30
#define BI_OFF_IMG_SIZE        0x34
#define BI_OFF_IMG_CHECK       0x38
#define BOOTINFO_IMG_KEY       0x43474D49UL  /* 'I','M','G','C' (LE) */

/* メモリアドレス */
#define LOAD_BUF           LAYOUT_MEM_BOOT_COMPRESSED_BASE   /* vmkernel.lz4 一時読み込み先 */
#define LOW_IMAGE_SIZE     (508*KIB)  /* 低位直読み 0x10000-0x8EFFF */
#define MAX_IMAGE_SIZE     (638*KIB)  /* 標準 2HD の必須部品 + 64 KiB の余白を確保 */

/* ASMから呼ばれるセクタ読み込み関数 (loader_hdd_new.asm で定義) */
extern void boot_read_sector_asm(u32 lba, u8 *buf);

/* ASMのTVRAM表示関数 */
extern void boot_print_asm(u32 tvram_addr, const char *msg);

/* ASMのジオメトリパラメータ */
extern u8 param_da;
extern u8 param_heads;
extern u8 param_spt;

/* ext2 ミニリーダー API */
int  ext2m_init(u32 part_lba);
u32  ext2m_lookup(const char *path);
/* The linker supplies the standard 2HD budget for this build. */
extern const char hdd_image_limit[];
static inline u32 hdd_image_capacity(u32 window_bytes)
{
    u32 budget = (u32)hdd_image_limit;
    return budget < window_bytes ? budget : window_bytes;
}
void boot_size_error(u32 length, u32 limit);
int boot_a20_ready(void);
unsigned boot_ram_units(void);
int ext2m_read_file(u32 ino, u8 **buf, u32 *length);
#define EXT2M_ERR_RAM (-4)
#define EXT2M_ERR_A20 (-5)
#define EXT2M_ERR_TOO_BIG  (-2)   /* i_size > max_size (切り詰めない、N8) */
#define EXT2M_ERR_SHORT    (-3)   /* 穴で最後まで読めない */

/* boot_main の区画未発見 (VK32 の CRC エラーとは別の契約)。 */
#define BOOT_ERR_NOPART (-7)

/* LZ4 token の長さ欄と little-endian match offset。 */
#define LZ4_TOKEN_BITS      4
#define LZ4_LENGTH_MASK     ((1 << LZ4_TOKEN_BITS) - 1)
#define LZ4_OFFSET_BYTES    2
#define BOOT_LZ4_ERR_OUTPUT (-2)

/* LZ4 デコーダ */
int  boot_lz4_decode(const u8 *src, int compressed_size,
                     u8 *dst, int dst_capacity);

/* VK32 イメージの検査と展開 (boot/vk32_boot.c)。
 *   file[0..file_size) を検査し、各エントリを window + (load_addr - VK32_LOAD_MIN)
 *   へ展開する。ローダでは window = (u8 *)VK32_LOAD_MIN。ホスト試験は大きな
 *   配列を渡す (展開先を帯の中の相対位置で受ける)。
 *   成功で 0 と *out_crc = ファイル全体の CRC32、失敗で VK32_ERR_*。 */
int  vk32_boot(const u8 *file, u32 file_size, u8 *window, u32 *out_crc);
const char *vk32_strerror(int rc);

#endif /* BOOT_DEFS_H */
