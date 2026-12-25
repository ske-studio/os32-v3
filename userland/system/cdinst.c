#ifndef __cdecl
#define __cdecl __attribute__((cdecl))
#endif
/* ======================================================================== */
/*  CDINST.C — OS32 CDパッケージインストーラー v2.0                          */
/*                                                                          */
/*  CD-ROM (ISO 9660) 上の .PKG ファイルからHDDにインストールする。           */
/*  - インストールタイプ選択 (Minimal / Normal / Full)                       */
/*    1 = BOOT + MINIMAL (CUI のみ、起動 FD と同じ集合)、2 = + GUI + NORMAL、 */
/*    3 = + DEBUG。展開は依存の順 MINIMAL → GUI → NORMAL → DEBUG。中身は配備マニフェストの */
/*    タグから tools/mkpkg.py --plan が作る (構成は build/packages.yaml)     */
/*  - 128 項目を超えるパッケージは NAME.PKG, NAME2.PKG, … に分かれている。   */
/*    連番を欠けるまで順に展開する                                          */
/*  - BOOT.PKG はブートセクタ直接書込み (IPL / ローダ)                       */
/*  - 他のPKGは /hd0 マウントポイントにファイルシステム展開                  */
/*  v3.0 (票 TASK_HDD_INSTALL 段 2): hd0 の扱いを FD の install と共通の     */
/*    inst_hdd.c / inst_disk.c に移した。区画表は PC-98 標準配置、IPL の      */
/*    [8]/[9] と区画の CHS は BIOS 幾何、区画は LBA 1632 以上の最初の BIOS    */
/*    シリンダ境界から 置けるだけ。空のディスクか OS32 の項目 1 つ (再作成) */
/*    だけを扱う。**全検査** (パッケージの必須の中身・ローダ ≤ 8192 B・      */
/*    vmkernel.lz4 の上限・展開先の容量・hd0 の幾何とモードとマウント) → */
/*    確認画面と y/N → (表が使えなければ ERASE の打鍵 → LBA 0/1 の消去) →   */
/*    ext2_format_at → 区画表 → 読み戻し → マウント → ローダ / IPL → 展開 →  */
/*    sync の順。どこかで失敗すれば「完了」とは言わない。                    */
/* ======================================================================== */

#define OS32_DBG_SERIAL
#include "msg_inst.h"
#include "msg/os32_msg.h"
#include "os32api.h"
#include "../../sdk/include/stat32.h"
#include "rt/dbgserial.h"
#include "rt/pkg.h"
#include "inst_hdd.h"
#include "sys/include/config.h"
#include "sys/include/endian_le.h"
#include "sys/include/platform_hd_drive.h"
#include "sys/include/platform_install_boot.h"

#define CD_MOUNT "/cd0"
#define HDD_MOUNT "/hd0"

/* パッケージファイルパス。BOOT は分割しない (セクタへ直接書く) */
#ifdef PLATFORM_INSTALL_CD_DIR
#define PKG_DIR     CD_MOUNT "/" PLATFORM_INSTALL_CD_DIR
#else
/* 移行前の機種は従来のルート配置を使う。 */
#define PKG_DIR     CD_MOUNT
#endif
#define PKG_BOOT    PKG_DIR "/BOOT.PKG"
/* 分割されうるパッケージのベース名 (build/packages.yaml と一致させる。
 * make check-packages-host が突き合わせる)。連番は 2..PKG_SERIES_MAX */
#define PKG_BASE_MINIMAL "MINIMAL"
#define PKG_BASE_GUI     "GUI"
#define PKG_BASE_NORMAL  "NORMAL"
#define PKG_BASE_DEBUG   "DEBUG"
#define PKG_SERIES_MAX   9
#define PKG_PATH_BUF     ((int)sizeof(PKG_DIR "/12345678.PKG"))

/* MINIMAL に無ければ HDD から起動できない物 (段 2-11 の必須の中身) */
#ifdef PLATFORM_INSTALL_ROOT_FILE
#define PKG_NEED_KERNEL PLATFORM_INSTALL_ROOT_FILE
#else
#define PKG_NEED_KERNEL  "/boot/vmkernel.lz4"
#endif
#define PKG_NEED_SHELL   "/sys/shell.bin"
/* 色定数 */
#define COL_TITLE  (0xE1 | 0x40)
#define COL_NORMAL 0xE1
#define COL_GREEN  0x81
#define COL_CYAN   0xA1
#define COL_RED    (0x41)
#define COL_YELLOW 0xC1

static KernelAPI *api;
static const char *usr_dev;
static int committed;
static InstNeed rear;
static u32 rear_block, rear_free, rear_inodes;
static int path_eq(const char *a, const char *b);
static int make_dirs(int on_rear);

typedef struct {
    u8        *data;            /* BOOT.PKG のデータ部 (mem_alloc) */
    const u8 *assets[PLATFORM_BOOT_COUNT];
    u32 sizes[PLATFORM_BOOT_COUNT];
} BootImg;

/* 展開の前に作るディレクトリ (親が先)。新しく作った ext2 なのでどれも作れる
 * はず — 1 つでも作れなければ未完成として止める */
static const char *const init_dirs[] = {
    "/hd0/sys", "/hd0/boot", "/hd0/bin", "/hd0/sbin", "/hd0/usr",
    "/hd0/usr/bin", "/hd0/usr/man", "/hd0/etc", "/hd0/data", "/hd0/home",
    "/hd0/home/user", "/hd0/tmp"
};
#define INIT_DIRS ((int)(sizeof(init_dirs) / sizeof(init_dirs[0])))

/* 外部プログラムの入口を最初の関数に置く。 */
static void print(u8 attr, const char *s);
static void println(u8 attr, const char *s);
static int getkey(void);
static int check_cd(void);
static int pkg_exists(const char *path);
static void pkg_series_path(char *buf, const char *base, int n);
static int pkg_series_count(const char *base);
static int report_missing_packages(int choice);
static void boot_img_free(BootImg *b);
static int preflight(int choice, BootImg *b, InstTarget *t);
static int install_packages(int choice, const InstTarget *target, const BootImg *boot);

int __cdecl main(int argc, char **argv, KernelAPI *_api)
{
    static BootImg boot;
    static InstTarget tgt;
    int choice, ret;

    usr_dev = NULL;
    committed = 0;
    api = _api;
    if (api->sys_isatty(1)) {
        os32_msg_bind("app:inst", api->mem_alloc, MSG_INST_BUF_BYTES);
        os32_msg_load();
    }
    if (argc > 1) {
        if (argc != 3 || !path_eq(argv[1], "-u") ||
            argv[2][0] != 'h' || argv[2][1] != 'd' || argv[2][2] < '0' ||
            argv[2][2] > '9' || hd_partition_number(argv[2] + 3) < 0) {
            println(COL_RED, os32_msg(M_CD_USAGE));
            return 1;
        }
        usr_dev = argv[2];
    }
    dbg_init(api);
    DBG("[cdinst] started");

    println(COL_TITLE, "========================================");
    println(COL_TITLE, os32_msg(M_CD_TITLE));
    println(COL_TITLE, "========================================");
    print(COL_NORMAL, "\n");

    /* CD-ROMマウント */
    print(COL_NORMAL, os32_msg(M_MOUNT_CD));
    {
        int mr = api->sys_mount(CD_MOUNT, "cd0", "iso9660");
        if (mr == 0)
            println(COL_GREEN, "OK");
        else
            println(COL_YELLOW, os32_msg(M_SKIPPED));
    }

    /* CD-ROM確認 */
    print(COL_NORMAL, os32_msg(M_CHECK_CD));
    if (!check_cd()) return 1;
    println(COL_GREEN, "OK");

    /* パッケージ一覧 */
    print(COL_NORMAL, "\n");
    println(COL_NORMAL, os32_msg(M_PACKAGES));
    if (pkg_exists(PKG_BOOT))    println(COL_CYAN, "  [*] BOOT.PKG");
    {
        static const char *const bases[4] = {
            PKG_BASE_MINIMAL, PKG_BASE_GUI, PKG_BASE_NORMAL, PKG_BASE_DEBUG
        };
        int b, n, count;
        for (b = 0; b < 4; b++) {
            count = pkg_series_count(bases[b]);
            for (n = 1; n <= count; n++) {
                char path[PKG_PATH_BUF];
                pkg_series_path(path, bases[b], n);
                api->kprintf(COL_CYAN, "  [*] %s\n", path + sizeof(PKG_DIR));
            }
        }
    }

    /* インストールタイプ選択 (中身は build/packages.yaml の振り分け) */
    print(COL_NORMAL, "\n");
    println(COL_NORMAL, os32_msg(M_TYPE));
    /* 1 は「起動して、HDD に入れて、壊れたときに直して、残りを取ってこられる」
     * レスキュー兼インストーラ (2026-09-25)。既定フォントと一般コマンドは 2 */
    println(COL_NORMAL, os32_msg(M_MINIMAL));
    println(COL_NORMAL, os32_msg(M_NORMAL));
    println(COL_NORMAL, os32_msg(M_FULL));
    println(COL_NORMAL, os32_msg(M_CANCEL));
    print(COL_NORMAL, "\n");

    print(COL_YELLOW, os32_msg(M_SELECT));
    do {
        choice = getkey();
    } while (choice < '0' || choice > '3');
    api->kprintf(COL_NORMAL, "%c\n", choice);

    if (choice == '0') {
        println(COL_NORMAL, os32_msg(M_CANCELLED));
        return 0;
    }

    /* 選んだ型に要るパッケージが媒体に揃っているか、HDD を消す前に見る。
     * 欠けたものは名前を全部出す (古い CD / 焼き損じの切り分け用) */
    if (report_missing_packages(choice) != 0) {
        println(COL_RED, os32_msg(M_LACKS));
        return 1;
    }

    /* 全検査 (段 2-11 / N4 / N6 / N8)。1 つでも欠ければ 1 セクタも書かない */
    if (preflight(choice, &boot, &tgt) != 0) return 1;

    print(COL_NORMAL, "\n");
    inst_hdd_describe(api, &tgt);
    if (usr_dev) api->kprintf(COL_YELLOW, os32_msg(M_CD_KEEP), usr_dev);
    api->kprintf(COL_RED, os32_msg(M_FORMAT),
                 hdprep_device_name(tgt.plan.drive));
    print(COL_YELLOW, os32_msg(M_CONTINUE));
    {
        /* [0-3] は 1 字で決まるので、選択の後の Enter (端末が「1」と一緒に送る
         * CR / LF / CRLF、後から押した Enter) が残る。その最初の 1 つは選択の
         * 行末として捨てる (取り消しにしない)。次の Enter だけなら取り消し */
        int k = inst_hdd_getkey_after_key(api);
        /* 表示できる字だけ映す (NUL や制御文字は答え = N として扱うが映さない) */
        api->kprintf(COL_NORMAL, "%c\n", (k >= 0x20 && k <= 0x7E) ? k : ' ');
        if (k != 'y' && k != 'Y') {
            println(COL_NORMAL, os32_msg(M_CANCELLED_CLEAN));
            boot_img_free(&boot);
            return 0;
        }
    }
    /* 表が使えないディスクは y の後に ERASE の打鍵 (受けなければ何も書かない) */
    if (inst_hdd_ask_erase(api, &tgt) != 0) {
        boot_img_free(&boot);
        return 0;
    }

    /* === インストール実行 (R3-1) === */
    print(COL_NORMAL, "\n");
    println(COL_GREEN, os32_msg(M_INSTALLING));

    /* hd0 のマウントを外す (起動時の自動マウントの ctx は旧 FS の
     * スーパーブロック / GDT を持ったまま)。外れなければ消去も format もしない
     * (umount 自身の sync は書き出し得る)。ERASE を受けていればここで LBA 0/1 を
     * 消す (インストーラ自身の最初の書き込み) */
    if (inst_hdd_release(api, &tgt) != 0) {
        boot_img_free(&boot);
        return 1;
    }
    /* ext2 → 区画表 → 読み戻し → /hd0 にマウント */
    if (inst_hdd_prepare(api, &tgt) != 0) {
        boot_img_free(&boot);
        return 1;
    }
    if (!PLATFORM_BOOT_AFTER_FILES && !usr_dev) {
        ret = platform_install_package_boot(api, &tgt, boot.assets, boot.sizes);
        boot_img_free(&boot);
        if (ret != 0) return 1;
    }

    /* ディレクトリ構造を作成 */
    print(COL_CYAN, os32_msg(M_CREATING));
    int mr = make_dirs(0);
    if (mr) {
        if (PLATFORM_BOOT_AFTER_FILES || usr_dev) boot_img_free(&boot);
        inst_hdd_incomplete(api, os32_msg(M_INST_NO_DIRS), mr);
        return 1;
    }
    println(COL_GREEN, " OK");

    /* パッケージの展開・同期・完了表示。展開の後の必須の実物は install_packages が
     * 完了を出す前に見る (required_on_hd0) */
    ret = install_packages(choice, &tgt, &boot);
    if (PLATFORM_BOOT_AFTER_FILES || usr_dev) boot_img_free(&boot);
    if (ret != PKG_OK && committed) {
        api->kprintf(COL_RED, os32_msg(M_CD_RETRY), usr_dev);
        return 1;
    }
    if (ret != PKG_OK) inst_hdd_incomplete(api, os32_msg(M_PACKAGE_FAILED), ret);
    return ret == PKG_OK ? 0 : 1;
}

/* ---- ユーティリティ ---- */

static void print(u8 attr, const char *s)
{
    api->kprintf(attr, "%s", s);
}

static void println(u8 attr, const char *s)
{
    api->kprintf(attr, "%s\n", s);
}

/* 鍵は inst_hdd_getkey (0 以上はすべて入力、CR の直後の LF は捨てる) */
static int getkey(void)
{
    return inst_hdd_getkey(api);
}

static int has_type(const char *path, int type)
{
    OS32_Stat64 st;
    return os32_stat32(api, path, &st) == 0 && (st.st_mode & OS_S_IFMT) == type;
}

static int check_cd(void)
{
    OS32_Stat64 st;
#ifdef PLATFORM_INSTALL_CD_DIR
    if (has_type(CD_MOUNT "/BOOT.PKG", OS_S_IFREG) &&
        !has_type(CD_MOUNT "/PC98", OS_S_IFDIR) &&
        !has_type(CD_MOUNT "/PPC", OS_S_IFDIR)) {
        println(COL_RED, os32_msg(M_OLD_LAYOUT));
        return 0;
    }
#endif
    if (os32_stat32(api, PKG_BOOT, &st) == 0 && st.st_size_lo > 0) return 1;
    println(COL_RED, "NOT FOUND");
    println(COL_RED, os32_msg(M_NO_BOOT));
    return 0;
}

static int pkg_exists(const char *path)
{
    OS32_Stat64 st;
    return (os32_stat32(api, path, &st) == 0) ? 1 : 0;
}

/* 分割の n 本目 (1 始まり) のパス: n = 1 は "NORMAL.PKG"、
 * n >= 2 は "NORMAL<n>.PKG" */
static void pkg_series_path(char *buf, const char *base, int n)
{
    const char *pre = PKG_DIR "/";
    const char *ext = ".PKG";
    int i = 0;

    while (*pre && i < PKG_PATH_BUF - 1) buf[i++] = *pre++;
    while (*base && i < PKG_PATH_BUF - 1) buf[i++] = *base++;
    if (n >= 2 && i < PKG_PATH_BUF - 1) buf[i++] = (char)('0' + n);
    while (*ext && i < PKG_PATH_BUF - 1) buf[i++] = *ext++;
    buf[i] = '\0';
}

/* 媒体にある分割の本数 (0 = 1 本も無い) */
static int pkg_series_count(const char *base)
{
    char path[PKG_PATH_BUF];
    int n;

    for (n = 1; n <= PKG_SERIES_MAX; n++) {
        pkg_series_path(path, base, n);
        if (!pkg_exists(path)) break;
    }
    return n - 1;
}

/* 型 choice ('1'〜'3') に要るパッケージのうち媒体に 1 本も無いものの名前を
 * 出し、その数を返す (0 = 揃っている)。要る順は展開の順と同じ */
static int report_missing_packages(int choice)
{
    static const char *const need[4] = {
        PKG_BASE_MINIMAL, PKG_BASE_GUI, PKG_BASE_NORMAL, PKG_BASE_DEBUG
    };
    /* need[i] が要る最小の型 */
    static const char need_from[4] = { '1', '2', '2', '3' };
    int i, missing = 0;

    for (i = 0; i < 4; i++) {
        if (choice < need_from[i]) continue;
        if (pkg_series_count(need[i]) == 0) {
            api->kprintf(COL_RED, os32_msg(M_NO_PKG), need[i]);
            missing++;
        }
    }
    return missing;
}

/* 大文字小文字を無視してサフィックス一致判定 */
static int str_endswith(const char *s, const char *suffix)
{
    int slen = 0, suflen = 0;
    const char *p;
    char c1, c2;

    for (p = s; *p; p++) slen++;
    for (p = suffix; *p; p++) suflen++;
#ifdef PLATFORM_INSTALL_STREAM_PACKAGE
    if (suflen != slen) return 0;
#else
    if (suflen > slen) return 0;
#endif

    p = s + slen - suflen;
    while (*suffix) {
        c1 = *p; c2 = *suffix;
        if (c1 >= 'A' && c1 <= 'Z') c1 += 32;
        if (c2 >= 'A' && c2 <= 'Z') c2 += 32;
        if (c1 != c2) return 0;
        p++;
        suffix++;
    }
    return 1;
}

/* ======================================================================== */
/*  BOOT.PKG の読み込み (承認前。書くのはマウントの確認の後)                 */
/*  boot_hdd.bin → LBA 0 (IPL)、loader_hdd.bin → LBA 2〜                    */
/*  注: kernel.bin の生書き込みは廃止した (loader v3 は ext2 の             */
/*  /boot/vmkernel.lz4 を読む)。                                            */
/* ======================================================================== */

static void boot_img_free(BootImg *b)
{
#ifdef PLATFORM_INSTALL_RELEASE_ASSETS
    PLATFORM_INSTALL_RELEASE_ASSETS(api);
#endif
    if (b->data) api->mem_free(b->data);
    b->data = 0;
}

static int pkg_data_ok(const char *path, const PkgInfo *info);

/* 戻り値 0 = IPL とローダが揃った。失敗は表示して負 (何も書いていない) */
static int load_boot_pkg(BootImg *b)
{
    static PkgInfo info;
    u32 comp_size, offset;
    int ret, i;
#ifdef PLATFORM_INSTALL_STREAM_PACKAGE
    u32 positions[PLATFORM_BOOT_COUNT] = {0};
#else
    int rd, fd;
#endif

    b->data = 0;
    for (i = 0; i < PLATFORM_BOOT_COUNT; i++) {
        b->assets[i] = 0;
        b->sizes[i] = 0;
    }

    ret = pkg_parse(api, PKG_BOOT, &info);
    if (ret != PKG_OK) {
        api->kprintf(COL_RED, os32_msg(M_BOOT_PARSE), ret);
        return ret;
    }
    DBGF("[cdinst] BOOT.PKG: %d files, flags=0x%02x",
         info.entry_count, info.header.flags);

    /* BOOT.PKGは非圧縮でなければならない */
    if (info.header.flags & PKG_FLAG_LZSS) {
        println(COL_RED, os32_msg(M_COMPRESSED));
        return PKG_ERR_CORRUPT;
    }

    comp_size = info.header.comp_size;
    if (comp_size == 0) {
        println(COL_RED, os32_msg(M_NO_DATA));
        return PKG_ERR_CORRUPT;
    }
    if (!pkg_data_ok(PKG_BOOT, &info)) return PKG_ERR_CORRUPT;
#ifndef PLATFORM_INSTALL_STREAM_PACKAGE
    b->data = (u8 *)api->mem_alloc(comp_size);
    if (!b->data) {
        println(COL_RED, os32_msg(M_BOOT_MEMORY));
        return PKG_ERR_NOMEM;
    }
    fd = api->sys_open(PKG_BOOT, KAPI_O_RDONLY);
    if (fd < 0) { boot_img_free(b); return PKG_ERR_IO; }
    api->sys_lseek(fd, (int)info.data_offset, SEEK_SET);
    rd = api->sys_read(fd, b->data, (int)comp_size);
    api->sys_close(fd);
    if (rd != (int)comp_size) {
        println(COL_RED, os32_msg(M_TRUNCATED));
        boot_img_free(b);
        return PKG_ERR_IO;
    }

#endif
    offset = 0;
    for (i = 0; i < info.entry_count; i++) {
        const PkgEntry *ent = &info.entries[i];
        if (ent->type != PKG_TYPE_FILE) continue;
        if (ent->size > comp_size - offset) {
            println(COL_RED, os32_msg(M_MISMATCH));
            boot_img_free(b);
            return PKG_ERR_CORRUPT;
        }
        for (int j = 0; j < PLATFORM_BOOT_COUNT; j++) {
            if (str_endswith(ent->path, platform_boot_entries[j])) {
#ifdef PLATFORM_INSTALL_STREAM_PACKAGE
                if (!ent->size || b->sizes[j]) {
                    api->kprintf(COL_RED, os32_msg(M_DUPLICATE), ent->path);
                    return PKG_ERR_CORRUPT;
                }
                positions[j] = info.data_offset + offset;
#else
                b->assets[j] = b->data + offset;
#endif
                b->sizes[j] = ent->size;
                break;
            }
        }
        offset += ent->size;
    }
    for (i = 0; i < PLATFORM_BOOT_COUNT; i++) {
#ifdef PLATFORM_INSTALL_STREAM_PACKAGE
        if (b->sizes[i]) continue;
#else
        if (b->assets[i]) continue;
#endif
        api->kprintf(COL_RED, os32_msg(M_LACKS_FILE), platform_boot_entries[i]);
        boot_img_free(b);
        return PKG_ERR_CORRUPT;
    }
#ifdef PLATFORM_INSTALL_STREAM_PACKAGE
    ret = PLATFORM_INSTALL_STREAM_PACKAGE(api, PKG_BOOT, positions, b->sizes);
    if (ret) inst_hdd_refused(api, os32_msg(M_BOOT_PLAN), ret);
    return ret;
#else
    return 0;
#endif
}

/* ======================================================================== */
/*  展開の事前検査 (承認前): 選んだ型のパッケージを全部 pkg_parse し、       */
/*  前置 (/hd0) で溢れる項目・必須の中身・要る容量を見る。                   */
/*  戻り値 0 = 通る。kernel_len に MINIMAL の /boot/vmkernel.lz4 の長さ。    */
/* ======================================================================== */

static int path_eq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* PKG のデータ部が表と一致するか (Codex 往復 1 の P1-1)。事前検査はヘッダと
 * 表しか読まないので、データ部が切れた媒体や orig_size = 0 のヘッダは展開の
 * 途中 (か黙って空のファイル) で初めて分かっていた。書く前に:
 *   ファイルの項目の大きさの和 = orig_size、無圧縮なら comp_size = orig_size、
 *   PKG の長さ = データ部の先頭 + comp_size */
static int pkg_data_ok(const char *path, const PkgInfo *info)
{
    OS32_Stat64 st;
    u32 sum = 0;
    int i;

    for (i = 0; i < info->entry_count; i++) {
        if (info->entries[i].type != PKG_TYPE_FILE) continue;
        if (info->entries[i].size > 0xFFFFFFFFUL - sum) return 0;   /* 桁あふれ */
        sum += info->entries[i].size;
    }
    if (sum != info->header.orig_size) {
        inst_print(api->kprintf, COL_RED, M_TOTAL,
                     path, sum, info->header.orig_size);
        return 0;
    }
    if (!(info->header.flags & PKG_FLAG_LZSS) && info->header.comp_size != sum) {
        inst_print(api->kprintf, COL_RED, M_STORED, path,
                     info->header.comp_size, sum);
        return 0;
    }
    int rc = os32_stat32(api, path, &st);
    if (rc != 0 ||
        info->header.comp_size > 0xFFFFFFFFUL - info->data_offset ||
        st.st_size_lo != info->data_offset + info->header.comp_size) {
        inst_print(api->kprintf, COL_RED, M_FILE_SIZE,
                     path, rc == 0 ? st.st_size_lo : 0, info->data_offset + info->header.comp_size);
        return 0;
    }
    return 1;
}

/* 項目のパスが /hd0 の外へ出ないか (Codex 往復 1 の P1-2、P2-5)。
 * 0 = 通る。断るときは表示して負 */
static int pkg_paths_ok(const char *path, const PkgInfo *info)
{
    int i, rc;

    for (i = 0; i < info->entry_count; i++) {
        rc = inst_check_path(info->entries[i].path);
        if (rc != 0) {
            api->kprintf(COL_RED, "  %s: %s: %s\n", path, inst_reason(rc),
                         info->entries[i].path);
            return rc;
        }
    }
    return 0;
}

/* 必須のファイルの**最終の**大きさ (Codex 往復 2 P1-2)。展開は MINIMAL → GUI →
 * NORMAL → DEBUG、各 PKG の中は項目の順に O_TRUNC で書くので、後から来た同じ
 * パスの項目 (大きさ 0 を含む) が前のものを置き換える。事前検査も同じ順に
 * たどって、最後に書かれる大きさで判定する。 */
static u32 g_final_kernel, g_final_shell;

static int under(const char *path, const char *dir)
{
    while (*dir && *path == *dir) { path++; dir++; }
    return !*dir && (!*path || *path == '/');
}

static const char *const rear_dirs[] = { SYS_USR_NAMES, NULL };

static int rear_path(const char *path)
{
    for (int i = 0; rear_dirs[i]; i++)
        if (under(path, rear_dirs[i])) return 1;
    return 0;
}

/* /usr 自体は後ろのルート。付けた後に作るのはその下と別の入口の分。 */
static int rear_init_dir(const char *path)
{
    return !path_eq(path, HDD_MOUNT "/usr") && rear_path(path + sizeof(HDD_MOUNT) - 1);
}

static int make_dirs(int on_rear)
{
    for (int i = 0; i < INIT_DIRS; i++) {
        const char *path = init_dirs[i];
        if (on_rear && !rear_init_dir(path)) continue;
        int rc = api->sys_mkdir(path);
        if (on_rear && rc == OS32_ERR_EXIST && has_type(path, OS_S_IFDIR)) continue;
        if (rc) {
            inst_print(api->kprintf, COL_RED, M_MKDIR_CODE, path, rc);
            return rc;
        }
    }
    return 0;
}

/* ext2_raw_open resolves a numbered OS32 partition without mounting it. */
static int inspect_rear(const InstTarget *t)
{
    int number = hd_partition_number(usr_dev + 3);
    u32 sectors;
    if (t->erase_needed || !t->root_number ||
        usr_dev[2] - '0' != t->plan.drive || number == t->root_number ||
        api->ext2_raw_open(usr_dev, 0, &sectors)) {
        println(COL_RED, os32_msg(M_CD_PARTITION));
        return -1;
    }
    u8 sb[EXT2_SECTOR_SIZE * EXT2_SUPER_SECTORS];
    if (api->ext2_raw_io(0, EXT2_SUPER_LBA, EXT2_SUPER_SECTORS, sb)) goto invalid;
    u32 log = le32_rd(sb + EXT2_SB_LOG_BLOCK_SIZE_OFF);
    u32 blocks = le32_rd(sb + EXT2_SB_BLOCKS_COUNT_OFF);
    u32 first = le32_rd(sb + EXT2_SB_FIRST_DATA_BLOCK_OFF);
    u32 group = le32_rd(sb + EXT2_SB_BLOCKS_PER_GROUP_OFF);
    if (le16_rd(sb + EXT2_SB_MAGIC_OFF) != EXT2_SUPER_MAGIC ||
        ext2_bad_block_size(log) ||
        ext2_bad_features(le32_rd(sb + EXT2_SB_REV_LEVEL_OFF),
                          le32_rd(sb + EXT2_SB_FEATURE_INCOMPAT_OFF),
                          le32_rd(sb + EXT2_SB_FEATURE_RO_COMPAT_OFF)) ||
        !group || blocks <= first || blocks > (sectors >> (1 + log)) ||
        (blocks - first - 1) / group >= INST_EXT2_MAX_GROUPS) goto invalid;
    rear_block = EXT2_BLOCK_SIZE << log;
    rear_free = le32_rd(sb + EXT2_SB_FREE_BLOCKS_COUNT_OFF);
    rear_inodes = le32_rd(sb + EXT2_SB_FREE_INODES_COUNT_OFF);
    inst_need_init(&rear);
    for (int i = 0; rear_dirs[i]; i++) inst_need_dir(&rear);
    for (int i = 0; i < INIT_DIRS; i++)
        if (rear_init_dir(init_dirs[i])) inst_need_dir(&rear);
    return 0;
invalid:
    api->kprintf(COL_RED, os32_msg(M_CD_EXT2), usr_dev);
    return -1;
}

static int measure_packages(int choice, InstNeed *need, u32 *kernel_len)
{
    static const char *const bases[4] = {
        PKG_BASE_MINIMAL, PKG_BASE_GUI, PKG_BASE_NORMAL, PKG_BASE_DEBUG
    };
    static const char need_from[4] = { '1', '2', '2', '3' };
    static PkgInfo info;
    char path[PKG_PATH_BUF];
    int b, n, count, i, ret;

    *kernel_len = 0;
    g_final_kernel = 0;
    g_final_shell = 0;
    for (b = 0; b < 4; b++) {
        if (choice < need_from[b]) continue;
        count = pkg_series_count(bases[b]);
        for (n = 1; n <= count; n++) {
            pkg_series_path(path, bases[b], n);
            ret = pkg_parse(api, path, &info);
            if (ret != PKG_OK) {
                inst_print(api->kprintf, COL_RED, M_PARSE, path, ret);
                return ret;
            }
            i = pkg_first_overflow(&info, 4);   /* strlen("/hd0") */
            if (i >= 0) {
                inst_print(api->kprintf, COL_RED, M_PKG_PATH, path,
                             info.entries[i].path);
                return PKG_ERR_TOOLONG;
            }
            if (pkg_paths_ok(path, &info) != 0) return PKG_ERR_CORRUPT;
            if (!pkg_data_ok(path, &info)) return PKG_ERR_CORRUPT;
            for (i = 0; i < info.entry_count; i++) {
                const PkgEntry *ent = &info.entries[i];
                if (ent->type == PKG_TYPE_DIR) {
                    inst_need_dir(usr_dev && b && rear_path(ent->path) ? &rear : need);
                    continue;
                }
                /* pkg_extract はファイルとディレクトリしか書かない。それ以外の型は
                 * 黙って飛ばされる (必須が検査を通って展開されない) ので断る */
                if (ent->type != PKG_TYPE_FILE) {
                    inst_print(api->kprintf, COL_RED, M_ENTRY,
                                 path, (u32)ent->type, ent->path);
                    return PKG_ERR_CORRUPT;
                }
                if (usr_dev && b && (under(ent->path, "/home") || under(ent->path, "/data") ||
                                     path_eq(ent->path, SYS_SYSTEM_CFG))) {
                    api->kprintf(COL_RED, "  %s: %s\n", path, ent->path);
                    return PKG_ERR_CORRUPT;
                }
                if (usr_dev && b && rear_path(ent->path)) {
                    rear.files++;
                    rear.blocks += ext2_file_blocks(ent->size, rear_block);
                    if (ent->size > INST_EXT2_MAX_FILE) rear.too_big++;
                } else inst_need_file(need, ent->size);
                if (path_eq(ent->path, PKG_NEED_KERNEL)) g_final_kernel = ent->size;
                if (path_eq(ent->path, PKG_NEED_SHELL)) g_final_shell = ent->size;
            }
        }
    }
    *kernel_len = g_final_kernel;
    if (g_final_kernel == 0 || g_final_shell == 0) {
        api->kprintf(COL_RED, os32_msg(M_REQUIRED),
                     g_final_kernel == 0 ? PKG_NEED_KERNEL : PKG_NEED_SHELL);
        return PKG_ERR_CORRUPT;
    }
    return PKG_OK;
}

/* ======================================================================== */
/*  パッケージ展開 (パスを /hd0 配下にリマップ)                              */
/* ======================================================================== */

static int install_package_hd(const char *path, const char *label)
{
    PkgInfo info;
    int ret, i;

    api->kprintf(COL_CYAN, os32_msg(M_INSTALL_PKG), label);

    ret = pkg_parse(api, path, &info);
    if (ret != PKG_OK) {
        println(COL_RED, os32_msg(M_PARSE_ERROR));
        return ret;
    }

    api->kprintf(COL_NORMAL, " (%d files, v%d)", info.entry_count,
                 info.header.version);

    /* 前置 (/hd0) で溢れる項目があれば**展開を始める前に**断る (票
     * TASK_VFS_FD_PATH v3 の追記)。以前は溢れた分を切り詰め、後のファイルが
     * 前のファイルを上書きし得た。外部で作られた PKG への消費側の保護。 */
    i = pkg_first_overflow(&info, 4);   /* strlen("/hd0") */
    if (i >= 0) {
        api->kprintf(COL_RED, os32_msg(M_PATH), info.entries[i].path);
        return PKG_ERR_TOOLONG;
    }

    /* /hd0 の外へ出るパスと未知の型は展開の前に断る (事前検査と同じ規則をもう一度) */
    if (pkg_paths_ok(path, &info) != 0) return PKG_ERR_CORRUPT;
    for (i = 0; i < info.entry_count; i++) {
        if (info.entries[i].type != PKG_TYPE_FILE && info.entries[i].type != PKG_TYPE_DIR) {
            api->kprintf(COL_RED, os32_msg(M_UNKNOWN), info.entries[i].path);
            return PKG_ERR_CORRUPT;
        }
    }

    /* パスに /hd0 プレフィックスを追加 */
    for (i = 0; i < info.entry_count; i++) {
        char orig[PKG_MAX_PATH];
        int j;

        for (j = 0; j < PKG_MAX_PATH - 1 && info.entries[i].path[j]; j++)
            orig[j] = info.entries[i].path[j];
        orig[j] = '\0';

        info.entries[i].path[0] = '/';
        info.entries[i].path[1] = 'h';
        info.entries[i].path[2] = 'd';
        info.entries[i].path[3] = '0';
        for (j = 0; orig[j] && j + 4 < PKG_MAX_PATH - 1; j++)
            info.entries[i].path[4 + j] = orig[j];
        info.entries[i].path[4 + j] = '\0';
    }

    ret = pkg_extract(api, path, &info);
    if (ret != PKG_OK) {
        api->kprintf(COL_RED, os32_msg(M_EXTRACT), ret);
        print(COL_NORMAL, "\n");
        return ret;
    }

    println(COL_GREEN, " OK");
    return PKG_OK;
}

/* ======================================================================== */
/*  パッケージの展開 (MINIMAL → GUI → NORMAL → DEBUG) と同期                */
/*                                                                          */
/*  **どのパッケージの失敗でも止める** (Codex / Opus 実装レビュー ラリー 1)。 */
/*  以前は MINIMAL だけ戻り値を見ていたので、NORMAL 以降が PATH TOO LONG や  */
/*  容量不足で失敗しても後続へ進み、最後に "Installation Complete" を出して   */
/*  いた。失敗したら失敗したパッケージ名を出し、完了表示は出さない。         */
/*  同期 (vfs_sync) の失敗も完了扱いにしない。                               */
/*  選んだ型のパッケージが媒体に 1 本も無いのも失敗 (黙って飛ばすと「Full を */
/*  選んだのに試験が入っていない」HDD が完了扱いになる)。                    */
/*  戻り値: PKG_OK = 完了 / それ以外 = 失敗した段の値                        */
/* ======================================================================== */

static int install_step(const char *path, const char *label)
{
    int ret = install_package_hd(path, label);
    if (ret != PKG_OK) {
        inst_print(api->kprintf, COL_RED, M_FAILED, label, ret);
        println(COL_RED, os32_msg(M_CD_ABORTED));
    }
    return ret;
}

/* base の分割をすべて (NAME.PKG, NAME2.PKG, …) 順に展開する */
static int install_series(const char *base)
{
    char path[PKG_PATH_BUF];
    char label[PKG_PATH_BUF];
    int n, count, ret;

    count = pkg_series_count(base);
    if (count == 0) {
        api->kprintf(COL_RED, os32_msg(M_MISSING_CD), base);
        println(COL_RED, os32_msg(M_CD_ABORTED));
        return PKG_ERR_IO;
    }
    for (n = 1; n <= count; n++) {
        pkg_series_path(path, base, n);
        /* 表示名 = パスからパッケージのディレクトリ と ".PKG" を除いたもの */
        {
            int i = 0;
            const char *p = path + sizeof(PKG_DIR);
            while (*p && *p != '.' && i < PKG_PATH_BUF - 1) label[i++] = *p++;
            label[i] = '\0';
        }
        ret = install_step(path, label);
        if (ret != PKG_OK) return ret;
    }
    return PKG_OK;
}

static int required_on_hd0(void)
{
    static const char *const path[2] = { "/hd0" PKG_NEED_KERNEL, "/hd0" PKG_NEED_SHELL };
    u32 want[2];
    OS32_Stat64 st;
    int i;

    want[0] = g_final_kernel;
    want[1] = g_final_shell;
    for (i = 0; i < 2; i++) {
        if (os32_stat32(api, path[i], &st) != 0 || (st.st_mode & OS_S_IFMT) != OS_S_IFREG ||
            st.st_size_lo == 0 || st.st_size_lo != want[i]) {
            inst_print(api->kprintf, COL_RED, M_SIZE,
                         path[i], want[i]);
            return 0;
        }
    }
    return 1;
}

static int set_usr_device(void)
{
    char cfg[sizeof("{\"USRDEV\":\"hd0p00\",\"USRSKIP\":0}")];
    int n = 0;
    for (const char *p = "{\"USRDEV\":\""; *p; p++) cfg[n++] = *p;
    for (const char *p = usr_dev; *p; p++) cfg[n++] = *p;
    for (const char *p = "\",\"USRSKIP\":0}"; *p; p++) cfg[n++] = *p;
    int fd = api->sys_open(HDD_MOUNT SYS_SYSTEM_CFG, KAPI_O_CREAT | KAPI_O_WRONLY | KAPI_O_TRUNC);
    if (fd < 0) return -1;
    int written = api->sys_write(fd, cfg, n);
    api->sys_close(fd);
    return written == n ? 0 : -1;
}

static int sync_files(void)
{
    /* ファイルシステムをディスクに同期 */
    print(COL_CYAN, os32_msg(M_CD_SYNCING));
    {
        int sret = api->vfs_sync();
        DBGF("[cdinst] vfs_sync=%d", sret);
        if (sret != 0) {
            api->kprintf(COL_RED, os32_msg(M_FAILED_RC), sret);
            println(COL_RED, os32_msg(M_CD_ABORTED));
            return sret;
        }
        println(COL_GREEN, " OK");
    }

    return PKG_OK;
}

static int finish_root(const InstTarget *target, const BootImg *boot)
{
    if (PLATFORM_BOOT_AFTER_FILES || usr_dev) {
        int ret = platform_install_package_boot(api, target, boot->assets, boot->sizes);
        if (ret != 0) return ret;
    }
    int rc = sync_files();
    if (rc) return rc;
#ifdef PLATFORM_INSTALL_FINISH
    if (PLATFORM_INSTALL_FINISH(api, 1)) return PKG_ERR_IO;
#endif
    return PKG_OK;
}

static int install_extra(int choice)
{
    int ret;
    /* 3. GUI → NORMAL (タイプ2以上)。GUI (gshell / libos32gui.shlib) を先に
     * 置く — NORMAL は GUI に依存しないが、GUI の後に展開すれば途中で止まっても
     * GUI 一式は揃っている。Minimal だけなら GUI は無く、system.cfg の GUI が整数 1
     * でもカーネルが "gshell load failed -> CUI shell" で CUI に落ちる */
    if (choice >= '2') {
        ret = install_series(PKG_BASE_GUI);
        if (ret != PKG_OK) return ret;
        ret = install_series(PKG_BASE_NORMAL);
        if (ret != PKG_OK) return ret;
    }

    /* 4. DEBUG (タイプ3 = Full) */
    if (choice >= '3') {
        ret = install_series(PKG_BASE_DEBUG);
        if (ret != PKG_OK) return ret;
    }

    /* 必須のファイルが /hd0 に事前検査のとおりの大きさで在る (最終の状態、
     * Codex 往復 2 P1-2 の二重の守り) */
    /* g_final_kernel = 0 は事前検査 (measure_packages) を通っていない呼び出し
     * (vfs_fd_path_host.c (旧版 de1397e10b99) が install_packages だけを回す) */
    if (g_final_kernel != 0 && !required_on_hd0()) {
        println(COL_RED, os32_msg(M_CD_ABORTED));
        return PKG_ERR_CORRUPT;
    }

    return PKG_OK;
}

static int install_packages(int choice, const InstTarget *target, const BootImg *boot)
{
    int ret;

    /* 2. MINIMAL → /hd0 配下に展開 (全タイプ) */
    ret = install_series(PKG_BASE_MINIMAL);
    if (ret != PKG_OK) return ret;

    if (usr_dev) {
        if (!required_on_hd0()) return PKG_ERR_CORRUPT;
        if (set_usr_device()) {
            println(COL_RED, os32_msg(M_CD_CFG));
            return PKG_ERR_IO;
        }
        ret = finish_root(target, boot);
        if (ret) return ret;
        committed = 1;
#ifndef PLATFORM_INSTALL_FINISH
        if (api->sys_umount_checked(HDD_MOUNT)) return PKG_ERR_IO;
#endif
        /* The published PowerMac hdN view is read-only. Use the numbered
         * partition for ordinary writes after the reservation ends. */
        int n = target->root_number;
        char root[] = "hd0p00";
        root[2] = usr_dev[2];
        root[4] = '0' + (n < 10 ? n : n / 10);
        root[5] = n < 10 ? 0 : '0' + n % 10;
        if (api->sys_mount(HDD_MOUNT, root, "ext2") ||
            api->sys_mount(HDD_MOUNT "/usr", usr_dev, "ext2")) return PKG_ERR_IO;
        if (make_dirs(1)) return PKG_ERR_IO;
    }
    ret = install_extra(choice);
    if (ret) return ret;
    ret = usr_dev ? sync_files() : finish_root(target, boot);
    if (ret) return ret;
    /* 完了 */
    print(COL_NORMAL, "\n");
    println(COL_GREEN, os32_msg(M_CD_COMPLETE));
    println(COL_NORMAL, os32_msg(M_CD_REBOOT));
    return PKG_OK;
}

/* 書く前の全検査。0 = 通る (b にブート像、t に hd0 の計画) */
static int preflight(int choice, BootImg *b, InstTarget *t)
{
    static InstNeed need;
    u32 kernel_len = 0;
    int i;

    print(COL_NORMAL, "\n");
    println(COL_NORMAL, os32_msg(M_CHECK));
    if (load_boot_pkg(b) != 0) {
        println(COL_RED, os32_msg(M_BOOT_INVALID));
        return -1;
    }
    if (usr_dev && (inst_hdd_check(api, t) || inspect_rear(t))) {
        boot_img_free(b);
        return -1;
    }
    inst_need_init(&need);
    if (usr_dev) inst_need_file(&need, 4096);
    for (i = 0; i < INIT_DIRS; i++) inst_need_dir(&need);
    if (measure_packages(choice, &need, &kernel_len) != PKG_OK) {
        println(COL_RED, os32_msg(M_INVALID));
        boot_img_free(b);
        return -1;
    }
    if (usr_dev && inst_check_free(&rear, rear_free, rear_inodes, NULL)) {
        api->kprintf(COL_RED, os32_msg(M_CD_SPACE), usr_dev);
        boot_img_free(b);
        return -1;
    }
    if ((!usr_dev && inst_hdd_check(api, t) != 0) ||
        inst_hdd_check_media(api, t, b->sizes, kernel_len, &need) != 0) {
        boot_img_free(b);
        return -1;
    }
    return 0;
}
