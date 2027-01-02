/* ======================================================================== */
/*  VFS.H — 仮想ファイルシステム抽象化レイヤー                                */
/*                                                                          */
/*  ext2/fat等を透過的に扱うための共通インターフェース。                      */
/*  Linuxライクなコマンド体系 (ls, cat, rm, mkdir等) を実現する。            */
/*                                                                          */
/*  マルチインスタンス対応: 各FSドライバは mount() でコンテキストを返し、    */
/*  以降の全操作は void *ctx 経由でインスタンスを識別する。                  */
/* ======================================================================== */

#ifndef VFS_H
#define VFS_H

#include "types.h"
#include "os32_kapi_shared.h"

typedef struct {
    u32       st_dev;     /* デバイスID (マウントポイント等) */
    u32       st_ino;     /* inode番号 (FS一意の識別子) */
    u16       st_mode;    /* ファイル種別 + パーミッション (16bit) */
    u16       st_nlink;   /* ハードリンク数 (FATでは常に 1) */
    u16       st_uid;     /* 所有ユーザー ID (OS32では固定化) */
    u16       st_gid;     /* 所有プログラム(グループ) ID */
    u32       st_size;    /* ファイルサイズ (バイト) */
    os_time_t st_atime;   /* 最終アクセス日時 (UNIX Epoch) */
    os_time_t st_mtime;   /* 最終更新日時 (UNIX Epoch) */
    os_time_t st_ctime;   /* 状態変更日時・作成日時 (UNIX Epoch) */
} OS32_Stat;

/* ファイルタイプ */
#define VFS_TYPE_FILE  OS32_FILE_TYPE_FILE
#define VFS_TYPE_DIR   OS32_FILE_TYPE_DIR

/* VFS制限値 */
#define VFS_MAX_PATH       OS32_MAX_PATH
#define VFS_MAX_PATH_DEPTH 32
#define VFS_MAX_DEVNAME    16
#define VFS_DEV_UNIT_MAX   4 /* Lexical units; independent of device presence. */
#define VFS_MAX_FS         8
#define VFS_FIRST_FILE_FD 3 /* stdin, stdout and stderr occupy 0..2. */
#define VFS_MAX_OPEN_FILES 25
#define VFS_MNTPATH_MAX    16

/* デバイス種別と、ops->mount() へ渡すデバイス指定のエンコード。
 * FS ドライバは必ず VFS_MOUNT_DEV_TYPE() で種別を確かめてから
 * VFS_MOUNT_DEV_ID() を使うこと。下位バイトだけを見ると、別種別の
 * 同一 unit 番号 (fd0 と hd0 等) を取り違えて同じ実デバイスを
 * 二重マウントする (2026-09-10 の ext2 スーパーブロック巻き戻し)。 */
#define VFS_HD_UNIT(id) ((id) & 3)
#define VFS_HD_PART(id) (((id) >> 2) & 63)
#define VFS_DEV_HD      0
#define VFS_DEV_FD      1
#define VFS_DEV_SERIAL  2
#define VFS_DEV_CD      3
#define VFS_DEV_HOSTDRV 4
#define VFS_DEV_RAM     5
#define VFS_DEV_LOOP    6
#define VFS_DEV_USB     7

#define VFS_MOUNT_DEV_ENCODE(t, i) ((((t) & 0xFF) << 8) | ((i) & 0xFF))
#define VFS_MOUNT_DEV_TYPE(x)      (((x) >> 8) & 0xFF)
#define VFS_MOUNT_DEV_ID(x)        ((x) & 0xFF)

/* エラーコード */
/* 値の定義元は sdk/include/os32/os32_kapi_shared.h の OS32_ERR_* (SSoT)。
 * 外部プログラムも同じ値を見るので、ここで独自の番号を振らないこと */
#define VFS_OK          0
#define VFS_ERR_IO       OS32_ERR_IO
#define VFS_ERR_NOTFOUND OS32_ERR_NOTFOUND
#define VFS_ERR_NOMOUNT  OS32_ERR_NOMOUNT
#define VFS_ERR_NOSPC    OS32_ERR_NOSPC
#define VFS_ERR_EXIST    OS32_ERR_EXIST
#define VFS_ERR_NOTDIR   OS32_ERR_NOTDIR
#define VFS_ERR_NOTEMPTY OS32_ERR_NOTEMPTY
#define VFS_ERR_ISDIR    OS32_ERR_ISDIR
/* 書き込みを受け付けない状態 (ext2 のエラー状態、票 B8 往復 5) */
#define VFS_ERR_ROFS     OS32_ERR_ROFS
/* 資源が満杯 (ext2 の links_count 上限など) */
#define VFS_ERR_FULL     OS32_ERR_FULL
#define VFS_ERR_INVAL    OS32_ERR_INVAL
/* このバックエンドが実装していない操作 (票 H3 の set_mtime 等)。
 * 「できなかった」ではなく「持っていない」— 呼び手はエラーにせず
 * 省略したことを表示して続ける。 */
#define VFS_ERR_NOSYS    OS32_ERR_NOSYS
/* 失効した FD (unlink / 置き換え rename / umount の後、票 TASK_VFS_FD_PATH) */
#define VFS_ERR_STALE    OS32_ERR_STALE
/* パスが長すぎる / 深すぎる。切り詰めずに断る (票 TASK_VFS_FD_PATH) */
#define VFS_ERR_NAMETOOLONG OS32_ERR_NAMETOOLONG
/* 使用中 (開いている SQLite DB の rename、使用中の loop イメージ) */
#define VFS_ERR_BUSY     OS32_ERR_BUSY

/* ディレクトリエントリ (FS共通) */
typedef struct {
    char name[VFS_MAX_PATH];
    u32  size;
    u8   type;    /* VFS_TYPE_FILE or VFS_TYPE_DIR */
    u8   size_hi[3];
} VfsDirEntry;

static inline void vfs_dirent_set(VfsDirEntry *e, const char *name, u64 size, u8 type)
{
    if (name != e->name) {
        u32 i = 0;
        while (i < sizeof(e->name) - 1 && name[i]) {
            e->name[i] = name[i];
            i++;
        }
        e->name[i] = 0;
    }
    e->size = (u32)size;
    e->type = type;
    e->size_hi[0] = (u8)(size >> 32);
    e->size_hi[1] = (u8)(size >> 40);
    e->size_hi[2] = (u8)(size >> 48);
}

typedef struct {
    u32 st_dev, st_ino;
    u16 st_mode, st_nlink, st_uid, st_gid;
    u64 st_size, st_blocks;
    os_time_t st_atime, st_mtime, st_ctime;
} VfsStat;

/* ディレクトリ列挙コールバック */
typedef void (*vfs_dir_cb)(const VfsDirEntry *entry, void *ctx);

/* inode で動く口 (票 TASK_VFS_FD_PATH 方針 v3)。**任意実装** — 持つ FS
 * (ext2 のみ) の FD は open 時の inode を記録し、以後の read / write / fstat /
 * 切り詰めはパスを引き直さずこの口で行う (rename・親の rename の後も同じ実体を
 * 指す)。持たない FS (FAT / HostDrv / ISO) は従来どおりパスで動く。
 *   lookup   … パスの inode 番号 (種別を問わない)。無ければ VFS_ERR_NOTFOUND
 *   read / write / stat / truncate … inode で。通常ファイル以外は VFS_ERR_ISDIR
 * 戻り値は VFS 番号体系 (read / write は正ならバイト数)。 */
typedef struct {
    int (*lookup)(void *ctx, const char *path, u32 *ino);
    int (*read)(void *ctx, u32 ino, void *buf, u32 size, u64 offset);
    int (*write)(void *ctx, u32 ino, const void *buf, u32 size, u64 offset);
    int (*stat)(void *ctx, u32 ino, VfsStat *buf);
    int (*truncate)(void *ctx, u32 ino);
    int (*size)(void *ctx, u32 ino, u64 *size, u32 *blocks512);
    void (*limit)(void *ctx, u64 *max);
    struct _Device *(*ahead)(void *ctx, u32 ino, void *buf, u32 size, u64 offset); /* 投げた装置。0 = 投げない */
} VfsInoOps;

/* Internal SQLite capabilities, explicitly supplied by the backend. A name,
 * transport or read-only permission alone never grants this capability. */
#define VFS_SQLITE_UNSUPPORTED 0
#define VFS_SQLITE_EXT2 1
typedef struct {
    int kind;
    int (*resize)(void *ctx, u32 ino, u32 size);
    int (*writable)(void *ctx);
} VfsSqliteOps;
typedef struct {
    u32 mount_generation;
    u32 file_id;
    int kind;
    int readonly;
} VfsSqliteIdentity;

/* FS操作テーブル (各FSドライバが実装)
 *
 * マルチインスタンス対応:
 *   mount()  → void* を返す (FSドライバ固有のコンテキスト)
 *   以降の全関数 → void *ctx を第1引数で受け取る
 *   umount() → コンテキストを解放する
 */
typedef struct {
    const char *name;                /* "ext2", "fat" */

    /* マウント/アンマウント */
    void *(*mount)(int dev_id);      /* 成功: コンテキストptr, 失敗: NULL */
    void (*umount)(void *ctx);
    int  (*is_mounted)(void *ctx);

    /* stop があれば列挙中に照会し、成立時は資源を閉じ、部分列挙を負で返す。 */
    int  (*list_dir)(void *ctx, const char *path, vfs_dir_cb cb, void *user_ctx, int (*stop)(void));
    int  (*mkdir)(void *ctx, const char *path);
    int  (*rmdir)(void *ctx, const char *path);

    /* ファイル操作 (パス文字列ベース) */
    int  (*read_file)(void *ctx, const char *path, void *buf, u32 max_size);
    int  (*write_file)(void *ctx, const char *path, const void *data, u32 size);
    int  (*unlink)(void *ctx, const char *path);
    int  (*rename)(void *ctx, const char *oldpath, const char *newpath);

    /* ストリーム操作 (シーク・部分読み書き対応用) */
    int  (*get_file_size)(void *ctx, const char *path, u64 *size);
    int  (*read_stream)(void *ctx, const char *path, void *buf, u32 size, u32 offset);
    int  (*write_stream)(void *ctx, const char *path, const void *buf, u32 size, u32 offset);

    /* メタデータ */
    int  (*sync)(void *ctx);

    /* ファイルシステム情報 */
    u32  (*total_blocks)(void *ctx);
    u32  (*free_blocks)(void *ctx);
    u32  (*block_size)(void *ctx);

    /* 追加: ファイル属性・状態 */
    int  (*stat)(void *ctx, const char *path, VfsStat *buf);

    /* 更新日時の設定 (票 H3)。**任意実装** — 埋めない FS ドライバは
     * ここが NULL のままになり (C89 の集成体初期化で残りはゼロ)、
     * vfs_set_mtime が VFS_ERR_NOSYS を返す。実装済みは ext2 だけ。
     * mtime は UNIX Epoch 秒 (UTC)。0 は「不明」の印なので受け付けない。 */
    int  (*set_mtime)(void *ctx, const char *path, os_time_t mtime);

    /* 排他的作成 (票 H2 §2-1、KAPI v53 の O_EXCL)。**任意実装** —
     * 埋めない FS ドライバはここが NULL のままになり (C89 の集成体初期化で
     * 残りはゼロ)、vfs_open が O_EXCL に VFS_ERR_NOSYS を返す。実装済みは
     * ext2 だけ。
     *
     * 契約: 「無いことの確認 → 作成」を **1 回の呼び出しの中で** 行う。
     *   VFS_OK          … 作った (長さ 0 の通常ファイル)
     *   VFS_ERR_EXIST   … その名前が既に在る (**種別を問わない** —
     *                     ディレクトリでも ISDIR ではなく EXIST)
     *   その他の負値     … 在るかどうかを判定できなかった。**「無い」と
     *                     読み替えず**その値をそのまま返す (票 B8)
     * 排他性の根拠は VFS が非再入でゲストが協調型であること。**ホスト側が
     * 同時に書ける FS では成り立たない**ので HostDrv / FAT / ISO9660 は
     * 実装しない。 */
    int  (*create_excl)(void *ctx, const char *path);

    /* inode で動く口 (上の VfsInoOps)。**任意実装** — NULL の FS は FD が
     * パスで動く。実装済みは ext2 だけ。 */
    const VfsInoOps *ino;

    /* 名前の比較規則 (Codex 実装レビュー ラリー 1 の B4)。**任意実装** —
     * NULL は「バイトごとに区別する」(ext2)。大文字小文字を区別しない FS
     * (FAT / HostDrv / ISO9660) は、名前の 1 バイトをその FS が比較に使う形へ
     * 畳む関数を置く。VFS は開いている SQLite DB の rename (BUSY) と使用中の
     * loop イメージ (pinned) の名前比較をこれに従わせる — バイト比較のままだと
     * FAT で `DB` と `db` が別名に見え、同じ実体の付け替え・削除をすり抜ける。 */
    u8 (*name_fold)(u8 c);
    const VfsSqliteOps *sqlite; /* optional; kernel internal, not KAPI */
    /* Optional task-context media/session generation hooks. Keep mount/ctx
     * shell alive; failed/changed check invalidates FDs permanently. Refresh
     * only on the next path operation, rebuilding backend internals. */
    int (*resource_check)(void *ctx, u32 *generation);
    int (*resource_refresh)(void *ctx);
    int (*unlink_target)(void *ctx, const char *path); /* follow final link for copy rollback */
    int (*same_file)(void *ctx, const char *first, const char *second);
    /* Optional read-only probe. Return ISDIR for directories. */
    int (*open_read)(void *ctx, const char *path, u64 *size);
    void (*part_range)(void *ctx, u32 *start, u32 *sectors);
    int (*read_at64)(void *ctx, const char *path, void *buf, u32 size, u64 offset);
    int (*write_at64)(void *ctx, const char *path, const void *buf, u32 size, u64 offset);
    int (*limit)(void *ctx, u64 *max);
    int (*path_probe)(void *ctx); /* new path only, before FD or callback */
} VfsOps;

/* Physical half-open sector ranges. Slot zero is busy too, -1 means free. */
int vfs_part_busy(int unit, u32 start, u32 sectors);
const char *vfs_part_prefix(int slot);

/* ---- VFS API ---- */

/* Register last in init; FULL/EXIST leave the table unchanged.
 * Registrations live for the whole boot. */
int vfs_register_fs(VfsOps *ops);

/* デバイス名 → デバイスID変換 ("hd0"→0, "fd0"→0等) */
int vfs_dev_parse(const char *name, int *dev_type, int *dev_id);

/* マウント/アンマウント */
typedef int (*vfs_usr_rule)(const char *prefix, int root_len, const char *dev);
void vfs_set_usr_rule(vfs_usr_rule rule);
int  vfs_mount(const char *prefix, const char *dev_name, const char *fstype);
void vfs_umount(const char *prefix);
/* 戻り値つきのアンマウント (KAPI sys_umount_checked、v64、票 TASK_HDD_INSTALL
 * §1-v3 N6)。先に FS の sync を呼ぶ。loop の像の FD が失効済みなら、
 * sync 失敗を端末で知らせ、未書込みの変更を捨てて VFS_OK を返す。
 *   VFS_OK           … 書き戻して (失効した loop は捨てて) アンマウントした
 *   VFS_ERR_BUSY     … ルート、または loop の像の FD を保持している
 *   VFS_ERR_NOTFOUND … その prefix はマウントされていない
 *   VFS_ERR_INVAL    … prefix が NULL
 *   sync の負値      … 書き戻せなかった (マウントは残る)
 * 既存の vfs_umount (void、sync の失敗を捨てる) は変えない ([ABI])。 */
int  vfs_umount_checked(const char *prefix);
/* HD 0〜3、OS32_DRV_LOOP(slot) または OS32_DRV_USB(n) のマウント数。ルート・別名も数える。
 * 対象外の番号は VFS_ERR_INVAL。KAPI dev_mount_count。 */
int  vfs_dev_mount_count(int drive);
int  vfs_is_mounted(const char *prefix);
const char *vfs_fsck_prefix(const char *path, int type, int id, void **ctx);
const char *vfs_fstype(const char *prefix);
int vfs_fs_info(const char *path, u32 index, OS32_FsInfo *out, u32 size);
const char *vfs_devname(const char *prefix);

/* ディレクトリ操作 */
int  vfs_ls(const char *path, vfs_dir_cb cb, void *ctx, int (*stop)(void));
/* Private enumeration window. Backends still emit every visible name so
 * errors and end-of-directory remain observable; metadata outside the window
 * may be omitted. Ordinary vfs_ls callbacks always require metadata. */
int vfs_ls_window(const char *path, u32 skip, u32 metadata_count,
                  vfs_dir_cb cb, void *ctx, int (*stop)(void));
int vfs_dir_needs_metadata(vfs_dir_cb cb, void *ctx);
int  vfs_mkdir(const char *path);
int  vfs_rmdir(const char *path);

/* ファイル操作 (パスベース・一括処理) */
int  vfs_read(const char *path, void *buf, u32 max_size);
int  vfs_write(const char *path, const void *data, u32 size);
int  vfs_same_file(const char *first, const char *second);
int  vfs_rm_target(const char *path);
int  vfs_rm(const char *path);
int  vfs_rename(const char *oldpath, const char *newpath);

/* ストリーム操作 (ファイルディスクリプタ・シーク対応) */
u32 vfs_path_mount_generation(const char *path);
int vfs_sqlite_backend(const char *path);
int vfs_sqlite_writable(const char *path);
int vfs_sqlite_fd_identity(int fd, VfsSqliteIdentity *out);
int vfs_sqlite_claim_main(int fd);
int vfs_resize_fd(int fd, u32 size);
int vfs_sync_fd(int fd);
int  vfs_open(const char *path, int mode);
void vfs_close(int fd);
/* 指定所有者 (res_owner_get() の値で open 時にタグ付け) の FD を一括クローズ。
 * vfs_fd_set_protect で保護された FD・SQLITE の FD は対象外。FONT の FD は
 * protect でなければ閉じる (exec_exit の安全網用) */
void vfs_close_owned(int owner);
int  vfs_read_ahead(int fd, void *buf, u32 size);
int  vfs_read_fd(int fd, void *buf, u32 size);
int  vfs_write_fd(int fd, const void *buf, u32 size);
int vfs_seek64(int fd, i64 offset, int whence, u64 *out);
int vfs_get_size64(int fd, u64 *out);
int vfs_lseek64(int fd, const OS32_Off64 *off, int whence, OS32_Off64 *out);
int vfs_stat64(const char *path, OS32_Stat64 *buf, u32 size);
int vfs_fstat64(int fd, OS32_Stat64 *buf, u32 size);
int vfs_stat_wide(const char *path, VfsStat *buf);
int vfs_fstat_wide(int fd, VfsStat *buf);
int vfs_stat_narrow(const VfsStat *st, OS32_Stat *buf);
int vfs_stat_copy64(const VfsStat *st, OS32_Stat64 *buf, u32 size);
void vfs_stat_blocks(VfsOps *ops, void *ctx, VfsStat *st);
int  vfs_seek(int fd, int offset, int whence);
int  vfs_tell(int fd);
u32  vfs_get_size(int fd);
int  vfs_isatty(int fd);
int  vfs_fd_set_protect(int fd, int on);
int  vfs_fd_is_protected(int fd);

/* Kernel-internal FD leases; not a KAPI/SDK interface. */
#define VFS_FD_GENERATION_MAX U32_MAX
#define VFS_FD_GENERIC 0
#define VFS_FD_SQLITE  1
typedef struct {
    int group_index;
    u32 generation;
} VfsSqliteCookie;
typedef struct {
    int fd;
    u32 generation;
    VfsSqliteCookie cookie;
} VfsSqliteLease;
int vfs_open_sqlite(const char *path, int mode, int owner,
                    const VfsSqliteCookie *cookie, int sqlite_flags,
                    VfsSqliteLease *out);
/* open returns VFS_OK and fills out only on success; owner >= 0,
 * cookie index >= 0 and generation != 0. The caller must validate group
 * state/identity (including rejecting future opens after quarantine).
 * FD generations never wrap, even across GENERIC reuse. No owner mutation.
 * All functions require the existing non-reentrant VFS calling discipline. */

/* Validation is read-only and performs no I/O. Close verifies the lease,
 * rejects quarantine and releases only the table entry (no backend close).
 * Neither function modifies the caller's lease. Failures return INVAL. */
int vfs_close_sqlite(const VfsSqliteLease *lease);
int vfs_validate_sqlite(const VfsSqliteLease *lease);
/* Count includes quarantined live members. Quarantine marks only matching
 * live members, is sticky/idempotent, and returns OK; NULL returns INVAL.
 * No group registry, group generation allocator or quarantine reset here. */
int vfs_count_sqlite(const VfsSqliteCookie *cookie);
int vfs_quarantine_sqlite(const VfsSqliteCookie *cookie);

/* ---- font の read lease (T7b-b1、kernel 内専用・KAPI ではない) ----
 * 公開の FD 経路 (vfs_read_fd / write / seek / tell / resize / sync /
 * set_protect / set_pinned) は FONT の FD を INVAL で断り、vfs_close は
 * 素通しする (SQLITE と同じ)。読むのは vfs_font_read_at だけで、位置を
 * 持たない (明示 offset で 1 回、短読はそのまま返す)。 */
#define VFS_FD_FONT    2
/* open flags。app は PIN、常駐 shell は PROTECT | PIN */
#define VFS_FONT_OPEN_PROTECT 1u  /* vfs_close_owned の安全網から外す */
#define VFS_FONT_OPEN_PIN     2u  /* 実体の unlink・置き換え rename を BUSY に */
/* font FD の予算 (T7 票の状態行 T7b-a6 の実測で決めた値)。
 * GUI アプリ 4 本が各 3 本 (face 2 本と .g16) を同時に開けるよう、
 * APP_TOTAL と FD 表を各 9 枠増やし、一般用の予約は保つ。
 *   RESERVED      … FEP 辞書・SQLite DB+journal・標準 redirect・pipe・loader の peak
 *   MAX_SHELL     … 常駐 shell の lease
 *   MAX_APP       … app の lease (owner ごと)
 *   MAX_APP_TOTAL … app の lease の合計 (park 中の app も数える)
 * 合計が FD 0〜2 を除いた VFS_MAX_OPEN_FILES に収まることは vfs_fd.c の
 * STATIC_ASSERT が見る。 */
#define VFS_FONT_FD_RESERVED      7
#define VFS_FONT_FD_MAX_SHELL     3
#define VFS_FONT_FD_MAX_APP       3
#define VFS_FONT_FD_MAX_APP_TOTAL 12
typedef struct {
    int fd;
    u32 generation;   /* open_files[fd].generation */
    int owner;        /* open 時に呼び手が渡した固定値 */
} VfsFontLease;
/* O_RDONLY 固定。通常ファイル以外は ISDIR / NOTFOUND、FD 枯渇は NOSPC。
 * 成功時だけ out / out_size を埋める。owner >= 0、flags は上の 2 つだけ */
int vfs_open_font(const char *path, int owner, u32 flags, VfsFontLease *out,
                  u32 *out_size);
/* 読み取りだけ・I/O なし。不一致は INVAL、失効 (stale) は STALE */
int vfs_validate_font(const VfsFontLease *l);
/* offset > size / len > size - offset は INVAL、len == 0 は 0。
 * 戻り = 実読込長 (len 未満もそのまま)、負 = VFS_ERR_* */
int vfs_font_read_at(const VfsFontLease *l, u32 offset, void *dst, u32 len);
/* 失効していても generation / owner が一致すれば解放する。不一致は INVAL */
int vfs_close_font(const VfsFontLease *l);

/* ファイル情報 */
/* stat が返す st_dev。FS ドライバは埋めないので VFS が正典
 * (VFS_MOUNT_DEV_ENCODE() + 1、未マウントは 0)。同一ファイル判定で
 * (st_dev, st_ino) の組を使う側が、別デバイスの同じ inode 番号を
 * 取り違えないようにするための値 */
u32  vfs_path_dev(const char *path);
int  vfs_stat(const char *path, OS32_Stat *buf);
int  vfs_fstat(int fd, OS32_Stat *buf);
/* 更新日時の設定 (票 H3)。KAPI スロット sys_set_mtime の実体。
 *   VFS_OK          … 設定した
 *   VFS_ERR_NOSYS   … その FS は set_mtime を持たない (エラーにしない)
 *   VFS_ERR_INVAL   … path が NULL / mtime == 0 (不明の印)
 *   VFS_ERR_NOMOUNT … 該当マウントなし
 *   VFS_ERR_NOTFOUND / VFS_ERR_IO … FS 側の失敗
 * **データを書き終えてから**呼ぶこと (書き込みは mtime を現在時刻で
 * 上書きするので、先に設定すると消える、設計書 §5.2)。 */
int  vfs_set_mtime(const char *path, os_time_t mtime);
/* メタデータ */
int  vfs_sync(void);
int  vfs_ctx_flush(void *fs_ctx);

/* カレントディレクトリ */
const char *vfs_cwd(void);
int vfs_chdir(const char *path);   /* 存在するディレクトリ以外は VFS_ERR_NOTFOUND / VFS_ERR_NOTDIR */

/* パスの種別判定。戻り値: VFS_KIND_DIR / VFS_KIND_FILE、負値は VFS_ERR_* */
#define VFS_KIND_FILE 0
#define VFS_KIND_DIR  1
int vfs_path_kind(const char *path);

/* パスの正規化 (相対→絶対)。**切り詰めずに断る** (票 TASK_VFS_FD_PATH):
 *   VFS_OK              … output に絶対名 (NUL 込み out_size 以内)
 *   VFS_ERR_NAMETOOLONG … 入力が NUL 抜き VFS_MAX_PATH - 1 を超える /
 *                         正規化の途中で要素が VFS_MAX_PATH_DEPTH を超える /
 *                         要素 1 つが 255 バイトを超える / 結果が out_size に
 *                         収まらない
 *   VFS_ERR_INVAL       … output が NULL / out_size <= 0
 * 相対パスは cwd + "/" + 入力を大きい一時領域で正規化してから判定する。
 * 失敗したとき output は空文字列。 */
int vfs_resolve_path(const char *input, char *output, int out_size);

/* ---- vfs.c と vfs_fd.c の間だけで使う (KAPI ではない) ----
 * FD 表は vfs_fd.c が持つので、名前空間を変える vfs.c がここを呼ぶ。 */
/* (fs_ctx, ino) の開いた FD に失効の印を付ける */
void vfs_fd_invalidate_ino(void *fs_ctx, u32 ino);
/* そのマウントの全 FD に失効の印を付け、fs_ctx を外す (umount の前に呼ぶ) */
int vfs_fd_mount_busy(void *ctx, int pinned_only);
void vfs_fd_invalidate_mount(void *fs_ctx);
/* rel_old / rel_new (同じマウントの相対名、rel_new は NULL 可) の rename が
 * 開いている SQLite DB・そのジャーナル・それらの祖先に当たるなら 1 */
int  vfs_fd_rename_busy(void *fs_ctx, const char *rel_old, const char *rel_new);
/* (fs_ctx, ino) か (inode を持たない FS なら) rel が使用中の固定 FD
 * (loop イメージ) に当たるなら 1。has_ino = 0 なら rel で比べる */
int  vfs_fd_pinned_busy(void *fs_ctx, int has_ino, u32 ino, const char *rel);
/* 失効の問い合わせ (常駐 SQLite 接続の開き直し判断用)。1 = 失効 */
int  vfs_fd_backing_stale(int fd);
int  vfs_ctx_backing_stale(void *ctx);
int  vfs_fd_is_stale(int fd);
/* 使用中の印 (loop_dev が付ける)。印の付いた実体の unlink と置き換えは BUSY */
int  vfs_fd_set_pinned(int fd, int on);
/* SQLite の DB / ジャーナルとして開いた印 (旧来の vfs_open 経路用)。
 * vfs_open_sqlite の FD には最初から付いている */
int  vfs_fd_set_sqlite_db(int fd);

/* 内部ルーターの公開 (vfs_fd.c向け) */
VfsOps *vfs_route(const char *path, char *rel_out, int max_rel, void **ctx_out);

/* レガシー互換ラッパー */
void vfs_sys_compat_shell_print(const char *s, u8 attr);

/* Permanent stale mark, preserving ctx (unlike invalidate_mount). */
void vfs_fd_stale_mount(void *ctx);
void vfs_resource_stale_mount(void *ctx);
int vfs_path_prepare(VfsOps *ops, void *ctx);
int vfs_resource_prepare(VfsOps *ops, void *ctx);
#endif /* VFS_H */
