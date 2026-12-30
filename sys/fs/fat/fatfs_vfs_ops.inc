#include "fat_write_run.h"

/* ======== FRESULT → VFSエラー変換 ======== */
static int ff_to_vfs(FRESULT fr)
{
    switch (fr) {
    case FR_OK:             return VFS_OK;
    case FR_NO_FILE:        return VFS_ERR_NOTFOUND;
    case FR_NO_PATH:        return VFS_ERR_NOTFOUND;
    case FR_INVALID_NAME:   return VFS_ERR_INVAL;
    case FR_DENIED:         return VFS_ERR_IO;
    case FR_EXIST:          return VFS_ERR_EXIST;
    case FR_WRITE_PROTECTED: return VFS_ERR_ROFS;
    case FR_NOT_READY:      return VFS_ERR_IO;
    case FR_DISK_ERR:       return VFS_ERR_IO;
    case FR_INT_ERR:        return VFS_ERR_IO;
    case FR_NOT_ENABLED:    return VFS_ERR_IO;
    case FR_NO_FILESYSTEM:  return VFS_ERR_IO;
    default:                return VFS_ERR_IO;
    }
}


/* 書込みが失敗した窓 (FF_FS_TINY) を捨て、後続の読みを回復する。
 * 他の開いた FIL は再マウントで失効する。元のエラーは呼び手へ返す。
 * f_mount の disk_initialize で NW も解除する。次の書込みで改めて検出する。 */
static int ff_write_result(FatFsCtx *fc, FRESULT fr)
{
    if (fr == FR_DISK_ERR || fr == FR_WRITE_PROTECTED) {
        /* FatFs は RES_WRPRT も FR_DISK_ERR にまとめる。再マウント前に確認。 */
        if (fr == FR_DISK_ERR && (disk_status(fc->pdrv) & STA_PROTECT))
            fr = FR_WRITE_PROTECTED;
        FAT_VFS_WRITE_RECOVER(fc);
    }
    return ff_to_vfs(fr);
}


/* ======== FRESULT → VFSエラー変換 (存在確認の入口だけ) ========
 * stat / get_size のように「在るか」を問う入口では FR_INVALID_NAME も
 * NOTFOUND に写す。ffconf.h は FF_USE_LFN 0 なので、8.3 に収まらない名前
 * (例: "settings.db-journal") は f_stat が FR_INVALID_NAME を返すが、
 * そのボリュームに**存在しえない名前**は stat の意味では「存在しない」。
 * KAPI v50 の db_open_existing は hot journal 検査で "<db>-journal" を
 * vfs_stat し、NOTFOUND 以外を IOERR と断じるため、INVAL のままだと
 * FDD ブート (root = FAT) で SQLITE_IOERR になっていた (2026-09-13)。
 * open / read / write 系は INVAL のまま — 呼び手が不正な名前を渡した、
 * という診断をつぶさないため。 */
static int ff_stat_to_vfs(FRESULT fr)
{
    if (fr == FR_INVALID_NAME) return VFS_ERR_NOTFOUND;
    return ff_to_vfs(fr);
}


/* ======== 名前の入口検査 (実装レビュー ラリー 2 の blocker) ========
 * FatFs は '\' を区切りと読み、0x20 以下のバイトで名前を打ち切り、"DISK." を
 * "DISK" と同じ SFN にする。VFS の BUSY / pinned は 1 バイトの fold で名前を
 * 比べるので、この綴りを素通しすると使用中の実体を別の綴りで消せた
 * (vfs_rm("/fd0/disk.img ") など)。意味の変わる綴りはここで INVAL で断る。
 * 規則と Win32 (HostDrv) との差は sys/fs/vfs_name_rules.inc。
 * FAT は**途中の空白も**断る — FatFs はそこで名前を打ち切るので、
 * "DISK.IMG ignored" も "DISK.IMG" になる (Win32 では途中の空白は正当)。 */
#include "../vfs_name_rules.inc"


/* ======== パスにボリューム接頭辞を付加 ========
 * 戻り値: VFS_OK / VFS_ERR_INVAL (FatFs が意味を変える名前) /
 *         VFS_ERR_NAMETOOLONG ("0:" 付きで out に収まらない)。
 * 名前を受け取る入口は**必ず**ここを通るので、検査もここに置く。
 *
 * **切り詰めない** (実装レビュー ラリー 3、Codex B1 / Opus): FD 起動では FAT が
 * "/" にマウントされるので、FS に届く相対パスは VFS の上限 (255 バイト) まで
 * 伸びる。以前は "0:" を前に付けた後 kstrncat が末尾を黙って落としたため、
 * 255 バイトの "…/disk1.imgXY" が 253 バイトの "…/disk1.img" になり、BUSY /
 * pinned の比較 (元の 255 バイトの名前) をすり抜けて使用中の実体を消せた。
 * 収まらなければ FatFs に何も渡さずに断る。 */
static int ff_make_path(const FatFsCtx *fc, const char *path, char *out, int max)
{
    int len;
    int rc;
    u32 need;

    out[0] = '\0';
    rc = vfs_name_rule_check(path, FAT_VFS_NAME_RULE);
    if (rc != VFS_OK) return rc;
    /* 要る大きさ: "0:" + (先頭に '/' が無ければ 1) + path + NUL。
     * 空の path は "0:/" (4 バイト) */
    if (path && path[0]) {
        need = (u32)FAT_VOLUME_PREFIX_LEN + (path[0] != '/' ? 1u : 0u) + kstrlen(path) + 1u;
    } else {
        need = FAT_VOLUME_NAME_CAP;
    }
    if (max < 0 || need > (u32)max) return VFS_ERR_NAMETOOLONG;
    /* "0:/path..." のような FatFs パスを構築 */
    out[0] = fc->vol[0];
    out[1] = ':';
    out[FAT_VOLUME_PREFIX_LEN] = '\0';
    len = FAT_VOLUME_PREFIX_LEN;

    if (path && path[0]) {
        if (path[0] != '/') {
            out[len++] = '/';
            out[len] = '\0';
        }
        /* kstrncat の n は「残り容量」ではなくバッファ全体サイズ
         * (strlcat セマンティクス)。max - len - 1 を渡すと数文字ぶん
         * 早く切り詰められていた */
        kstrncat(out, path, (u32)max);
    } else {
        out[len++] = '/';
        out[len] = '\0';
    }
    return VFS_OK;
}


/* FR_NO_PATH の時だけ、最後の要素を除く各区切りまでを調べる。 */
static int ff_no_path_to_vfs(char *fpath)
{
    FILINFO fno;
    char *p = fpath + FAT_VOLUME_PREFIX_LEN + 1;        /* 根の '/' の次 */
    for (; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        FRESULT fr = f_stat(fpath, &fno);
        *p = '/';
        if (fr != FR_OK) return VFS_ERR_NOTFOUND;       /* 途中が無い (ext2 と同じ) */
        if (!(fno.fattrib & AM_DIR)) return VFS_ERR_NOTDIR;
    }
    return VFS_ERR_NOTFOUND;
}

/* ======== ディレクトリ一覧 ======== */
static int fatfs_vfs_list(void *ctx, const char *path, vfs_dir_cb cb, void *user_ctx, int (*stop)(void))
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    int rc_path;
    char fpath[VFS_MAX_PATH];
    DIR dir;
    FILINFO fno;
    FRESULT fr;
    VfsDirEntry ve;
    int rc;

    rc_path = ff_make_path(fc, path, fpath, sizeof(fpath));
    if (rc_path != VFS_OK) return rc_path;

    fr = f_opendir(&dir, fpath);
    if (fr == FR_NO_PATH) {
        rc = ff_no_path_to_vfs(fpath);
        if (rc == VFS_ERR_NOTFOUND && f_stat(fpath, &fno) == FR_OK &&
            !(fno.fattrib & AM_DIR)) return VFS_ERR_NOTDIR;
        return rc;
    }
    if (fr != FR_OK) return ff_to_vfs(fr);

    /* 列挙の途中で f_readdir が失敗したら、そこで打ち切って**負**を返す。
     * それまでに callback へ渡した項目は取り消さない (部分列挙 + 負の戻り)。
     * 以前は打ち切った後も VFS_OK を返していたので、FDD (FAT) の I/O 失敗が
     * vfs_ls → sys_ls → install の copy_directory に届かず、欠けたファイルの
     * まま「成功」になっていた (S3I2-K、2026-09-14)。 */
    rc = VFS_OK;
    for (;;) {
        if (stop && stop()) { rc = VFS_ERR_IO; break; }
        fr = f_readdir(&dir, &fno);
        if (fr != FR_OK) {
            rc = ff_to_vfs(fr);
            break;
        }
        if (fno.fname[0] == '\0') break;

        vfs_dirent_set(&ve, fno.fname, fno.fsize,
                       (fno.fattrib & AM_DIR) ? VFS_TYPE_DIR : VFS_TYPE_FILE);
        if (stop && stop()) { rc = VFS_ERR_IO; break; }
        cb(&ve, user_ctx);
    }

    f_closedir(&dir);
    return rc;
}


/* 保持 FIL を要求位置へ合わせる。一括の要求位置は常に 0。 */
static int ff_read_file(void *ctx, const char *path, void *buf, u32 size,
                        u32 offset, int stream)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    int rc_path;
    char fpath[VFS_MAX_PATH];
    FRESULT fr;
    UINT br;

    rc_path = ff_make_path(fc, path, fpath, sizeof(fpath));
    if (rc_path != VFS_OK) return rc_path;

    fr = rc_read(&fc->read_cache, fc->dev_id, fpath, buf, size,
                 stream ? (FSIZE_t)offset : 0, &br);

    if (fr != FR_OK) return fr == FR_NO_PATH ? ff_no_path_to_vfs(fpath) : ff_to_vfs(fr);
    return (int)br;
}


/* ======== ファイル読み込み (一括) ======== */
static int fatfs_vfs_read(void *ctx, const char *path, void *buf, u32 max_size)
{
    return ff_read_file(ctx, path, buf, max_size, 0, 0);
}


/* 一括は作り直し、stream は既存内容を残して offset へ移る。 */
static int ff_write_file(void *ctx, const char *path, const void *data, u32 size,
                         u32 offset, int stream)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    int rc_path;
    char fpath[VFS_MAX_PATH];
    FIL fil;
    FRESULT fr, fr_close;
    UINT bw;

    rc_path = ff_make_path(fc, path, fpath, sizeof(fpath));
    if (rc_path != VFS_OK) return rc_path;

    rc_invalidate_all(&fc->read_cache);
    fr = f_open(&fil, fpath, FA_WRITE | (stream ? FA_OPEN_ALWAYS : FA_CREATE_ALWAYS));
    if (fr != FR_OK) return fr == FR_NO_PATH ? ff_no_path_to_vfs(fpath) : ff_write_result(fc, fr);

    if (stream) {
        fr = f_lseek(&fil, (FSIZE_t)offset);
        if (fr != FR_OK) { f_close(&fil); return ff_write_result(fc, fr); }
    }

    struct fat_write_run run = {
        .drive = fc->pdrv, .base = data, .size = size, .bps = fc->fatfs.ssize
    };
    fat_write_begin(&run);
    fr = f_write(&fil, data, size, &bw);
    /* f_close は最後のセクタとディレクトリエントリ (サイズ・クラスタ鎖) を
     * 書き戻す。ここが落ちると f_write が OK でも媒体には残らないので、
     * その結果も返す (f_write の失敗が先)。以前は捨てていたので、起動ログの
     * 最後のフラッシュが落ちても「保存成功」になっていた (2026-09-25)。
     * fatfs_vfs_sync は無条件に OK を返すので、閉じる時の失敗をここで
     * 拾わないと呼び手には見えない。 */
    fr_close = f_close(&fil);
    fat_write_end();

    if (fr != FR_OK) return ff_write_result(fc, fr);
    if (fr_close != FR_OK) return ff_write_result(fc, fr_close);
    if (!bw && size) return VFS_ERR_NOSPC;
    return (int)bw;
}


/* ======== ファイル書き込み (一括) ======== */
static int fatfs_vfs_write(void *ctx, const char *path, const void *data, u32 size)
{
    return ff_write_file(ctx, path, data, size, 0, 0);
}


/* ======== ファイル削除 ======== */
static int fatfs_vfs_unlink(void *ctx, const char *path)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    int rc_path;
    char fpath[VFS_MAX_PATH];

    rc_path = ff_make_path(fc, path, fpath, sizeof(fpath));
    if (rc_path != VFS_OK) return rc_path;
    rc_invalidate_all(&fc->read_cache);
    FRESULT fr = f_unlink(fpath);
    return fr == FR_NO_PATH ? ff_no_path_to_vfs(fpath) : ff_write_result(fc, fr);
}


/* ======== ディレクトリ作成 ======== */
static int fatfs_vfs_mkdir(void *ctx, const char *path)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    int rc_path;
    char fpath[VFS_MAX_PATH];

    rc_path = ff_make_path(fc, path, fpath, sizeof(fpath));
    if (rc_path != VFS_OK) return rc_path;
    rc_invalidate_all(&fc->read_cache);
    FRESULT fr = f_mkdir(fpath);
    return fr == FR_NO_PATH ? ff_no_path_to_vfs(fpath) : ff_write_result(fc, fr);
}


/* ======== ディレクトリ削除 ======== */
static int fatfs_vfs_rmdir(void *ctx, const char *path)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    int rc_path;
    char fpath[VFS_MAX_PATH];
    FILINFO fno;
    FRESULT fr;

    rc_path = ff_make_path(fc, path, fpath, sizeof(fpath));
    if (rc_path != VFS_OK) return rc_path;
    /* FatFs の f_unlink はファイルも (空の) ディレクトリも消す。rmdir が
     * ファイルを消すと、VFS の pinned / BUSY を通らない経路で使用中の
     * 実体を失う (実装レビュー ラリー 3、Opus)。先に種別を見て、
     * ディレクトリ以外は NOTDIR で断る。 */
    fr = f_stat(fpath, &fno);
    if (fr != FR_OK) return fr == FR_NO_PATH ? ff_no_path_to_vfs(fpath) : ff_stat_to_vfs(fr);
    if (!(fno.fattrib & AM_DIR)) return VFS_ERR_NOTDIR;
    rc_invalidate_all(&fc->read_cache);
    return ff_write_result(fc, f_unlink(fpath));
}


/* ======== リネーム ======== */
static int fatfs_vfs_rename(void *ctx, const char *old_path, const char *new_path)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    int rc_path;
    char fpath_old[VFS_MAX_PATH];
    char fpath_new[VFS_MAX_PATH];

    rc_path = ff_make_path(fc, old_path, fpath_old, sizeof(fpath_old));
    if (rc_path != VFS_OK) return rc_path;
    rc_path = ff_make_path(fc, new_path, fpath_new, sizeof(fpath_new));
    if (rc_path != VFS_OK) return rc_path;
    rc_invalidate_all(&fc->read_cache);
    FRESULT fr = f_rename(fpath_old, fpath_new);
    if (fr == FR_EXIST) {
        FILINFO so, sn;
        if (f_stat(fpath_old, &so) == FR_OK && f_stat(fpath_new, &sn) == FR_OK &&
            !(sn.fattrib & AM_DIR)) {
            if (so.fattrib & AM_DIR) return VFS_ERR_NOTDIR;
            fr = f_unlink(fpath_new);
            if (fr == FR_OK) fr = f_rename(fpath_old, fpath_new);
        }
    }
    if (fr == FR_NO_PATH) {
        FILINFO so;
        return ff_no_path_to_vfs(f_stat(fpath_old, &so) == FR_OK ? fpath_new : fpath_old);
    }
    return ff_write_result(fc, fr);
}


/* ======== ファイルサイズ取得 ======== */
static int fatfs_vfs_get_size(void *ctx, const char *path, u64 *size)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    int rc_path;
    char fpath[VFS_MAX_PATH];
    FILINFO fno;
    FRESULT fr;

    rc_path = ff_make_path(fc, path, fpath, sizeof(fpath));
    if (rc_path != VFS_OK) return rc_path;
    fr = f_stat(fpath, &fno);
    if (fr != FR_OK) return fr == FR_NO_PATH ? ff_no_path_to_vfs(fpath) : ff_stat_to_vfs(fr);
    *size = fno.fsize;
    return VFS_OK;
}


/* ======== ストリーム読み込み (オフセット指定) ======== */
static int fatfs_vfs_read_stream(void *ctx, const char *path, void *buf, u32 size, u32 offset)
{
    return ff_read_file(ctx, path, buf, size, offset, 1);
}


/* ======== ストリーム書き込み (オフセット指定) ======== */
static int fatfs_vfs_write_stream(void *ctx, const char *path, const void *data, u32 size, u32 offset)
{
    return ff_write_file(ctx, path, data, size, offset, 1);
}


/* ======== stat ======== */
static int fatfs_vfs_stat(void *ctx, const char *path, VfsStat *buf)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    int rc_path;
    char fpath[VFS_MAX_PATH];
    FILINFO fno;
    FRESULT fr;

    if (!buf) return VFS_ERR_INVAL;

    rc_path = ff_make_path(fc, path, fpath, sizeof(fpath));
    if (rc_path != VFS_OK) return rc_path;
    fr = f_stat(fpath, &fno);
    if (fr != FR_OK) return fr == FR_NO_PATH ? ff_no_path_to_vfs(fpath) : ff_stat_to_vfs(fr);

    kmemset(buf, 0, sizeof(VfsStat));
    buf->st_size = fno.fsize;
    /* FAT属性 → POSIXモードへの簡易変換 */
    if (fno.fattrib & AM_DIR) {
        buf->st_mode = (OS_S_IFDIR | OS32_DEFAULT_DIR_PERM); /* drwxr-xr-x */
    } else if (fno.fattrib & AM_RDO) {
        buf->st_mode = (OS_S_IFREG | OS32_DEFAULT_READONLY_PERM); /* -r--r--r-- */
    } else {
        buf->st_mode = (OS_S_IFREG | OS32_DEFAULT_FILE_PERM); /* -rw-r--r-- */
    }
    buf->st_mtime = dos_time_to_epoch(fno.fdate, fno.ftime);
    buf->st_atime = buf->st_mtime;
    buf->st_ctime = buf->st_mtime;

    return VFS_OK;
}


/* ======== sync ======== */
static int fatfs_vfs_sync(void *ctx)
{
    (void)ctx;
    /* FatFsはf_close/f_syncでフラッシュ済み */
    return VFS_OK;
}


/* ======== ブロック情報 ======== */
static u32 fatfs_vfs_total_blocks(void *ctx)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    return fc->fatfs.n_fatent - FAT_RESERVED_CLUSTERS; /* 総クラスタ数 */
}

static u32 fatfs_vfs_free_blocks(void *ctx)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    DWORD nclst;
    FATFS *fs;
    char vol[FAT_VOLUME_NAME_CAP];

    vol[0] = fc->vol[0];
    vol[1] = ':';
    vol[FAT_VOLUME_PREFIX_LEN] = '\0';

    if (f_getfree(vol, &nclst, &fs) != FR_OK) return 0;
    return (u32)nclst;
}

static u32 fatfs_vfs_block_size(void *ctx)
{
    FatFsCtx *fc = (FatFsCtx *)ctx;
    /* FF_MAX_SS != FF_MIN_SS の場合、ssize にランタイムセクタサイズが格納される */
#if FF_MAX_SS == FF_MIN_SS
    return (u32)fc->fatfs.csize * (u32)FF_MAX_SS;
#else
    return (u32)fc->fatfs.csize * (u32)fc->fatfs.ssize;
#endif
}
