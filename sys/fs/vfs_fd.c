/* ======================================================================== */
/*  VFS_FD.C — 仮想ファイルシステム (ファイルディスクリプタ管理)                 */
/*                                                                          */
/*  オープンされたファイルのテーブル(open_files)とシーク状態を管理し、       */
/*  FDベースの入出力(read, write)およびコンソール(TTY)への仮想化を行う。     */
/* ======================================================================== */

#include "vfs.h"
#include "dev.h"
#include "fd_redirect.h"
#include "os32_kapi_shared.h" /* O_RDONLY, SEEK_SET 等 */
#include "console.h"
#include "input_service.h"
#include "kstring.h"
#include "sys/kern/exec/exec.h"
#include "vfs_stdin.h"
#include "vfs_fd_stdin.inc"

#ifndef ATTR_WHITE
#define ATTR_WHITE   TATTR_WHITE
#endif

/* ======================================================================== */
/*  ストリーム操作 (ファイルディスクリプタ)                                  */
/* ======================================================================== */

typedef struct {
    int in_use;
    char path[VFS_MAX_PATH];
    u64 offset;
    u64 size;
    unsigned large : 1;
    int mode;
    VfsOps *ops;
    void *fs_ctx;       /* FSドライバ固有のインスタンスコンテキスト */
    u32 dev;            /* open 時のマウント (vfs_path_dev)。fstat の st_dev */
    int protect;        /* 1=カーネル常駐FD (exec_exitの自動クローズ対象外) */
    int owner;          /* GENERIC: current owner; SQLITE: explicit owner */
    int lifetime;
    VfsSqliteCookie cookie;
    u32 generation;
    int sqlite_flags;
    int quarantined;
    /* 票 TASK_VFS_FD_PATH 方針 v3。inode を持つ FS (ext2) の FD は open 時の
     * inode で読み書きし、パスを引き直さない (has_ino = 1)。 */
    int has_ino;
    u32 ino;
    int wrote;
    int stale;          /* 1 = 失効 (unlink / 置き換え rename / umount の後) */
    int pinned;         /* 1 = 使用中の loop イメージ (unlink・置き換えは BUSY) */
    u32 mount_generation;
    u32 resource_generation; /* backend の資源世代 (mount 自体の世代とは別) */
    int sqlite_main;
    int sqlite_db;      /* 1 = SQLite の DB / ジャーナル (rename は BUSY) */
} VfsFile;

static VfsFile open_files[VFS_MAX_OPEN_FILES];

static int vfs_fd_limit(const VfsFile *f, u64 *out)
{
    u64 max = U32_MAX;
    if (f->ops->ino && f->ops->ino->limit) f->ops->ino->limit(f->fs_ctx, &max);
    if (f->ops->limit) {
        int rc = f->ops->limit(f->fs_ctx, &max);
        if (rc) return rc;
    }
    *out = !f->large && max > S32_MAX ? S32_MAX : max;
    return 0;
}

int vfs_fd_mount_busy(void *ctx, int pinned_only)
{
    for (int i = VFS_FIRST_FILE_FD; i < VFS_MAX_OPEN_FILES; i++) {
        const VfsFile *f = &open_files[i];
        if (f->in_use && !f->stale && f->fs_ctx == ctx &&
            (!pinned_only || (f->pinned && f->lifetime != VFS_FD_FONT))) return 1;
    }
    return 0;
}

/* font FD の予算 (vfs.h、値は T7b-a6 の実測)。FD 0〜2 は標準入出力の予約 */
STATIC_ASSERT(VFS_FONT_FD_MAX_APP_TOTAL + VFS_FONT_FD_MAX_SHELL +
              VFS_FONT_FD_RESERVED <= VFS_MAX_OPEN_FILES - VFS_FIRST_FILE_FD,
              vfs_font_fd_budget);
STATIC_ASSERT(VFS_FONT_FD_MAX_APP <= VFS_FONT_FD_MAX_APP_TOTAL,
              vfs_font_fd_app_le_total);

static struct { Device *dev; void *buf; u64 off; u32 size; int fd; } ahead;
static int ahead_end(void)      /* 投げた分を待つ。1 = 全部入った */
{
    Device *dev = ahead.dev;
    ahead.dev = 0;
    return dev && dev_block_ioctl(dev, DEV_BLOCK_READ_END, 0) == 1;
}

/* 表の項目を空きに戻す (vfs_close / vfs_close_sqlite / vfs_close_font /
 * vfs_close_owned が共有)。backend は閉じない。lifetime と generation は
 * 残す (generation は再利用時に進め、lifetime は次の open が上書きする) */
static void fd_release(VfsFile *f)
{
    if (ahead.dev && f == &open_files[ahead.fd]) ahead_end();
    if (f->wrote && !f->stale) vfs_ctx_flush(f->fs_ctx);
    f->wrote = 0;
    f->in_use = 0;
    f->fs_ctx = (void *)0;
    f->protect = 0;
    f->owner = 0;
    f->stale = 0;
    f->pinned = 0;
    f->sqlite_db = 0;
}

/* ctx の外枠は refresh 後も同じ。旧 FD は新しい内部資源へ移さない。 */
static int fd_resource_check(VfsFile *f)
{
    u32 generation;
    int rc;
    if (f->stale) return VFS_ERR_STALE;
    if (!f->ops->resource_check) return VFS_OK;
    rc = f->ops->resource_check(f->fs_ctx, &generation);
    if (rc != VFS_OK) return rc;
    if (generation != f->resource_generation) {
        vfs_fd_stale_mount(f->fs_ctx);
        return VFS_ERR_STALE;
    }
    /* hook 自身が失効を通知した場合も backend へ進まない。 */
    return f->stale ? VFS_ERR_STALE : VFS_OK;
}

int vfs_read_ahead(int fd, void *buf, u32 size)
{
    ahead_end();
    if (fd < VFS_FIRST_FILE_FD || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    VfsFile *f = &open_files[fd];
    if (!f->in_use || f->lifetime == VFS_FD_FONT || (f->mode & KAPI_O_ACCMODE) == O_WRONLY) return VFS_ERR_INVAL;
    int rc = fd_resource_check(f);
    if (rc != VFS_OK || !f->has_ino || !f->ops->ino->ahead) return rc;
    ahead.dev = f->ops->ino->ahead(f->fs_ctx, f->ino, buf, size, f->offset);
    ahead.fd = fd; ahead.buf = buf; ahead.size = size; ahead.off = f->offset;
    return VFS_OK;
}

/* backend から明示 offset で 1 回読む (位置 f->offset は触らない)。
 * vfs_read_fd と vfs_font_read_at の共通部。戻り = 実読込長 / 負値 */
static int fd_read_backend(VfsFile *f, u64 off, void *dst, u32 len)
{
    if (f->has_ino) return f->ops->ino->read(f->fs_ctx, f->ino, dst, len, off);
    if (f->ops->read_at64)
        return f->ops->read_at64(f->fs_ctx, f->path, dst, len, off);
    if (f->ops->read_stream)
        return f->ops->read_stream(f->fs_ctx, f->path, dst, len, off);
    return VFS_ERR_INVAL;
}

/* 従来の「種別を確かめ、サイズを取り、必要なら作る / 切り詰める」経路。
 * O_EXCL が付いていない open はここを通る。*out_size に開いた時点の長さ。
 * 戻り値 VFS_OK / 負値 = VFS_ERR_*。 */
static int vfs_open_probe(VfsOps *ops, void *fs_ctx, const char *resolved,
                          const char *rel_path, int mode, u64 limit, u64 *out_size,
                          int *created)
{
    int rc, kind;

    *created = 0;
    if (ops->open_read && (mode & KAPI_O_ACCMODE) == O_RDONLY &&
        !(mode & (O_CREAT | O_TRUNC))) {
        rc = ops->open_read(fs_ctx, rel_path, out_size);
        if (!rc && *out_size > limit) return OS32_ERR_OVERFLOW;
        return rc;
    }

    /* ディレクトリは open できない。以前は get_file_size がディレクトリの
     * inode サイズを返すため open が通り、`cat /etc` が生のディレクトリ
     * ブロックを吐き、`mv dir x` が dir の生データを x に書いていた。
     *
     * **種別が確定しないときも open しない** (Codex 実装レビュー 往復 4 の B7)。
     * 「DIR に一致したときだけ弾く」作りだと、stat が読めずに kind が負値へ
     * なった経路が拒否をすり抜け、その先の get_file_size (ディレクトリでも
     * 成功する) が FD を発行してしまう — 上の不具合が開き直る。
     * 「エラー」を「ディレクトリではない」と読み替えない。
     *
     * NOTFOUND だけは続行する。下に O_CREAT の作成経路があるため。 */
    kind = vfs_path_kind(resolved);
    if (kind == VFS_KIND_DIR) return VFS_ERR_ISDIR;
    if (kind < 0 && kind != VFS_ERR_NOTFOUND) return kind;

    /* サイズ取得・存在確認 */
    if (!ops->get_file_size) {
        /* get_file_size非対応の場合、安全のためエラー */
        return VFS_ERR_INVAL;
    }
    rc = ops->get_file_size(fs_ctx, rel_path, out_size);

    if (rc != VFS_OK) {
        /* **作成へ進めるのは「本当に無い」と分かったときだけ** (票 B8 の ②)。
         * 以前はサイズ取得の**あらゆる失敗**でここへ来て空ファイルを書いて
         * いたので、「通常ファイルと確認済み → サイズ取得だけ一度 I/O 失敗
         * → 書き込みは成功」で、**O_TRUNC を付けていなくても既存の中身が
         * 黙って消えた**。O_CREAT あり・O_TRUNC なしは「無ければ作る、
         * あれば開く」という最も普通の書き込み用途なので被害が大きい。
         * 「読めなかった」を「無い」と読み替えない。 */
        if (rc != VFS_ERR_NOTFOUND) return rc;
        if (!(mode & O_CREAT)) return VFS_ERR_NOTFOUND;
        /* 作成処理 (サイズ0の空ファイルを作成してからサイズ取得等) */
        /* 今回は簡易的に0バイトでwriteして作らせる */
        if (!ops->write_file) return VFS_ERR_INVAL;
        rc = ops->write_file(fs_ctx, rel_path, "", 0);
        if (rc < 0) return rc;
        *out_size = 0;
        *created = 1;
        return VFS_OK;
    }

    if (*out_size > limit) return OS32_ERR_OVERFLOW;

    /* 追記の口が無い FS は、>> の出力を受け取る前に断る。 */
    if ((mode & (O_WRONLY | O_RDWR)) && !ops->ino && !ops->write_at64 && !ops->write_stream)
        return VFS_ERR_ROFS;

    /* inode を持つ FS は inode を取ってから inode で切り詰める
     * (vfs_open_internal)。ここでパスで切り詰めない。 */
    if (ops->ino) return VFS_OK;

    if ((mode & O_TRUNC) && (mode & (O_WRONLY | O_RDWR))) {
        /* 切り詰め：空ファイルで上書き。
         * **戻り値を見る** — 以前は捨てていたので、ext2 の一括書き込みが
         * 持つディレクトリ拒否 (sys/fs/ext2/ext2_file.c) のような失敗も消え、
         * 「切り詰まった」ことになっているサイズ 0 の FD が出ていた。 */
        if (!ops->write_file) return VFS_ERR_INVAL;
        rc = ops->write_file(fs_ctx, rel_path, "", 0);
        if (rc < 0) return rc;
        *out_size = 0;
    }
    return VFS_OK;
}

static int vfs_open_internal(const char *path, int mode, int owner,
                             const VfsSqliteCookie *cookie, int sqlite_flags,
                             int lifetime)
{
    int i, fd = -1;
    char resolved[VFS_MAX_PATH], rel_path[VFS_MAX_PATH];
    u64 file_size = 0;
    u32 resource_generation = 0;
    u32 ino = 0;
    int rc, created = 0, retried = 0;
    void *fs_ctx;
    VfsOps *ops;

    /* Preflight before even path probes. FD0-2 are reserved. A slot whose
     * generation reached MAX is retired on close, including GENERIC use.
     * Like the existing VFS, this path requires non-reentrant callers. */
    for (i = VFS_FIRST_FILE_FD; i < VFS_MAX_OPEN_FILES; i++) {
        if (!open_files[i].in_use &&
            open_files[i].generation < VFS_FD_GENERATION_MAX) {
            fd = i;
            break;
        }
    }
    if (fd == -1) return VFS_ERR_NOSPC; /* FD上限 */

    rc = vfs_resolve_path(path, resolved, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel_path, VFS_MAX_PATH, &fs_ctx);
    if (!ops) return VFS_ERR_NOMOUNT;
    rc = vfs_path_prepare(ops, fs_ctx);
    if (rc != VFS_OK) return rc;
    if (ops->resource_check) {
        rc = ops->resource_check(fs_ctx, &resource_generation);
        if (rc != VFS_OK) return rc;
    }

    /* ---- 排他的作成 O_EXCL (票 H2 §2-1、KAPI v53) ----
     *
     * **非対応 FS の判定を、種別検査 (vfs_path_kind) と作成処理より先に置く**
     * (票 H2 §6 往復 2)。後ろに置くと create_excl を持たない FS でも先に
     * 存在を調べてしまい、EXIST / ISDIR / I/O エラーが NOSYS より先に返る。
     * 呼び手 (hsync) は NOSYS を「一時ファイル方式が使えない」の印として
     * 直接上書きへ落ちない判断に使うので、ここで語が入れ替わると誤る。
     *
     *   O_EXCL 単独 (O_CREAT なし)  … VFS_ERR_INVAL
     *   create_excl を持たない FS   … VFS_ERR_NOSYS */
    VfsFile *file = &open_files[fd];
    file->ops = ops;
    file->fs_ctx = fs_ctx;
    file->large = !!(mode & KAPI_O_LARGEFILE);
open_probe:
    if ((mode & O_EXCL) && !created) {
        if (!(mode & O_CREAT)) return VFS_ERR_INVAL;
        if (!ops->create_excl) return VFS_ERR_NOSYS;
        /* マウント点は必ず在る — 契約 (vfs.h の create_excl) どおり EXIST。
         * NOSYS の判定の後に置く (呼び手が NOSYS を方式の選択に使う) */
        if (rel_path[0] == '/' && rel_path[1] == '\0') return VFS_ERR_EXIST;

        /* 「無いことの確認 → 作成」は FS 側の 1 回の呼び出しの中で行う。
         * ここで先に存在確認をしてから作ると、確認と作成の間に別の経路が
         * 割り込める作りになり O_EXCL の意味が無くなる。
         *
         * 戻り値は 3 値: OK = 作った / EXIST = 既に在る (**種別を問わない** —
         * ディレクトリでも ISDIR ではなく EXIST) / その他の負値 = 判定
         * できなかった (そのまま返す、票 B8)。
         * O_TRUNC は見ない — いま作った長さ 0 のファイルに切り詰める物は無い。 */
        rc = ops->create_excl(fs_ctx, rel_path);
        if (rc != VFS_OK) return rc;
        file_size = 0;
        created = 1;
    } else {
        int probe_created = 0;
        /* 再試行では作成・切り詰めを繰り返さず、作成済みの印を保持する。 */
        int probe_mode = retried ? mode & ~(O_TRUNC | (created ? O_CREAT : 0))
                                 : mode;
        u64 limit;
        rc = vfs_fd_limit(file, &limit);
        if (rc) return rc;
        rc = vfs_open_probe(ops, fs_ctx, resolved, rel_path, probe_mode,
                            limit, &file_size, &probe_created);
        if (rc != VFS_OK) return rc;
        created |= probe_created;
    }

    /* inode を持つ FS は inode を記録する (票 TASK_VFS_FD_PATH 方針 v3 の 1)。
     * **取れなければ open を失敗させる** — パスで動く FD に落とすと、失効の
     * 印を付けられない FD ができる。O_CREAT で作った後なら作ったものを消す。 */
    if (ops->ino) {
        rc = (ops->ino->lookup) ? ops->ino->lookup(fs_ctx, rel_path, &ino)
                                : VFS_ERR_IO;
        if (rc == VFS_OK && !created && !retried &&
            (mode & O_TRUNC) && (mode & (O_WRONLY | O_RDWR))) {
            /* 切り詰めも inode で (戻り値を見る。ディレクトリは ISDIR) */
            rc = (ops->ino->truncate) ? ops->ino->truncate(fs_ctx, ino)
                                      : VFS_ERR_INVAL;
            if (rc == VFS_OK) file_size = 0;
        }
        if (rc != VFS_OK) {
            if (created && ops->unlink) (void)ops->unlink(fs_ctx, rel_path);
            return rc;
        }
    }

    /* パス probe 中の再接続・媒体交換でも旧サイズの FD を発行しない。 */
    if (ops->resource_check) {
        u32 after;
        rc = ops->resource_check(fs_ctx, &after);
        if (rc != VFS_OK) return rc;
        if (after != resource_generation) {
            if (retried) return VFS_ERR_STALE;
            /* 次の path probe の prepare も新世代へ移し、旧 FD を失効する。 */
            vfs_fd_stale_mount(fs_ctx);
            resource_generation = after;
            retried = 1;
            goto open_probe;
        }
    }
    open_files[fd].generation++;
    kstrlcpy(open_files[fd].path, rel_path, VFS_MAX_PATH);
    open_files[fd].offset = 0;
    open_files[fd].size = file_size;
    open_files[fd].mode = mode;
    open_files[fd].dev = vfs_path_dev(resolved);
    open_files[fd].mount_generation = vfs_path_mount_generation(resolved);
    open_files[fd].resource_generation = resource_generation;
    open_files[fd].sqlite_main = 0;
    open_files[fd].protect = 0;
    open_files[fd].owner = owner;
    open_files[fd].lifetime = lifetime;
    open_files[fd].cookie.group_index = cookie ? cookie->group_index : 0;
    open_files[fd].cookie.generation = cookie ? cookie->generation : 0;
    open_files[fd].sqlite_flags = sqlite_flags;
    open_files[fd].quarantined = 0;
    open_files[fd].has_ino = ops->ino ? 1 : 0;
    open_files[fd].ino = ino;
    open_files[fd].wrote = created || ((mode & O_TRUNC) && (mode & (O_WRONLY | O_RDWR)));
    open_files[fd].stale = 0;
    open_files[fd].pinned = 0;
    open_files[fd].sqlite_db = cookie ? 1 : 0;
    open_files[fd].in_use = 1;

    return fd;
}

int vfs_open(const char *path, int mode)
{
    if (mode & ~(KAPI_O_ACCMODE | KAPI_O_CREAT | KAPI_O_TRUNC |
                 KAPI_O_EXCL | KAPI_O_LARGEFILE))
        return OS32_ERR_INVAL;
    return vfs_open_internal(path, mode, res_owner_get(),
                             (const VfsSqliteCookie *)0, 0, VFS_FD_GENERIC);
}

int vfs_open_sqlite(const char *path, int mode, int owner,
                    const VfsSqliteCookie *cookie, int sqlite_flags,
                    VfsSqliteLease *out)
{
    int fd;
    if (!path || !out || !cookie || cookie->group_index < 0 ||
        cookie->generation == 0 || owner < 0) return VFS_ERR_INVAL;
    fd = vfs_open_internal(path, mode, owner, cookie, sqlite_flags,
                           VFS_FD_SQLITE);
    if (fd < 0) return fd;
    out->fd = fd;
    out->cookie = *cookie;
    out->generation = open_files[fd].generation;
    return VFS_OK;
}

static int sqlite_cookie_equal(const VfsSqliteCookie *a,
                               const VfsSqliteCookie *b)
{
    return a->group_index == b->group_index && a->generation == b->generation;
}

int vfs_count_sqlite(const VfsSqliteCookie *cookie)
{
    int fd, count = 0;
    if (!cookie) return VFS_ERR_INVAL;
    for (fd = VFS_FIRST_FILE_FD; fd < VFS_MAX_OPEN_FILES; fd++) {
        if (open_files[fd].in_use && open_files[fd].lifetime == VFS_FD_SQLITE &&
            sqlite_cookie_equal(&open_files[fd].cookie, cookie)) count++;
    }
    return count;
}

int vfs_quarantine_sqlite(const VfsSqliteCookie *cookie)
{
    int fd;
    if (!cookie) return VFS_ERR_INVAL;
    for (fd = VFS_FIRST_FILE_FD; fd < VFS_MAX_OPEN_FILES; fd++) {
        if (open_files[fd].in_use && open_files[fd].lifetime == VFS_FD_SQLITE &&
            sqlite_cookie_equal(&open_files[fd].cookie, cookie))
            open_files[fd].quarantined = 1;
    }
    return VFS_OK;
}

int vfs_validate_sqlite(const VfsSqliteLease *lease)
{
    const VfsFile *f;
    if (!lease || lease->fd < VFS_FIRST_FILE_FD || lease->fd >= VFS_MAX_OPEN_FILES)
        return VFS_ERR_INVAL;
    f = &open_files[lease->fd];
    if (!f->in_use || f->lifetime != VFS_FD_SQLITE || f->quarantined ||
        f->generation != lease->generation ||
        !sqlite_cookie_equal(&f->cookie, &lease->cookie)) return VFS_ERR_INVAL;
    return VFS_OK;
}

int vfs_close_sqlite(const VfsSqliteLease *lease)
{
    VfsFile *f;
    if (vfs_validate_sqlite(lease) != VFS_OK) return VFS_ERR_INVAL;
    f = &open_files[lease->fd];
    /* 失効の印が付いていても解放できる (印は fs_ctx を触らない) */
    fd_release(f);
    return VFS_OK;
}

/* ---- font の read lease (T7b-b1、設計 t7bb12 §2-2) ---- */

int vfs_open_font(const char *path, int owner, u32 flags, VfsFontLease *out,
                  u32 *out_size)
{
    int fd;
    if (!path || !out || !out_size || owner < 0 ||
        (flags & ~(VFS_FONT_OPEN_PROTECT | VFS_FONT_OPEN_PIN)) != 0)
        return VFS_ERR_INVAL;
    fd = vfs_open_internal(path, O_RDONLY, owner, (const VfsSqliteCookie *)0,
                           0, VFS_FD_FONT);
    if (fd < 0) return fd;
    open_files[fd].protect = (flags & VFS_FONT_OPEN_PROTECT) ? 1 : 0;
    open_files[fd].pinned = (flags & VFS_FONT_OPEN_PIN) ? 1 : 0;
    out->fd = fd;
    out->generation = open_files[fd].generation;
    out->owner = owner;
    *out_size = open_files[fd].size;
    return VFS_OK;
}

int vfs_validate_font(const VfsFontLease *l)
{
    const VfsFile *f;
    if (!l || l->fd < VFS_FIRST_FILE_FD || l->fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    f = &open_files[l->fd];
    if (!f->in_use || f->lifetime != VFS_FD_FONT) return VFS_ERR_INVAL;
    if (f->generation != l->generation) return VFS_ERR_INVAL;
    if (f->owner != l->owner) return VFS_ERR_INVAL;
    if (f->stale) return VFS_ERR_STALE;
    return VFS_OK;
}

int vfs_font_read_at(const VfsFontLease *l, u32 offset, void *dst, u32 len)
{
    VfsFile *f;
    int rc = vfs_validate_font(l);
    if (rc != VFS_OK) return rc;
    f = &open_files[l->fd];
    rc = fd_resource_check(f);
    if (rc != VFS_OK) return rc;
    if (offset > f->size || len > f->size - offset) return VFS_ERR_INVAL;
    if (len == 0) return 0;
    if (!dst) return VFS_ERR_INVAL;
    return fd_read_backend(f, offset, dst, len);
}

int vfs_close_font(const VfsFontLease *l)
{
    int rc = vfs_validate_font(l);
    /* 失効 (STALE) でも generation / owner が一致すれば解放する。
     * 印は fs_ctx を触らない (vfs_close_sqlite と同じ) */
    if (rc != VFS_OK && rc != VFS_ERR_STALE) return VFS_ERR_INVAL;
    fd_release(&open_files[l->fd]);
    return VFS_OK;
}

void vfs_close(int fd)
{
    if (fd >= 0 && fd < VFS_MAX_OPEN_FILES) {
        /* lease の FD は lease 経由でだけ閉じる (生 FD の close は素通し) */
        if (open_files[fd].lifetime == VFS_FD_SQLITE) return;
        if (open_files[fd].lifetime == VFS_FD_FONT) return;
        fd_release(&open_files[fd]);
    }
}

void vfs_close_owned(int owner)
{
    int fd;
    for (fd = VFS_FIRST_FILE_FD; fd < VFS_MAX_OPEN_FILES; fd++) {
        VfsFile *f = &open_files[fd];
        if (!f->in_use) continue;
        if (f->lifetime == VFS_FD_SQLITE) continue;
        if (f->protect) continue;
        if (f->owner != owner) continue;
        /* FONT は vfs_close が素通しするので、ここで直接解放する (安全網) */
        if (f->lifetime == VFS_FD_FONT) { fd_release(f); continue; }
        vfs_close(fd);
    }
}

/* カーネル常駐FDの保護フラグ設定 (FEP辞書など、exec_exit の
 * FD一括クローズから除外したいFDに使用する) */
int vfs_fd_set_protect(int fd, int on)
{
    if (fd < VFS_FIRST_FILE_FD || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    if (!open_files[fd].in_use) return VFS_ERR_INVAL;
    if (open_files[fd].lifetime == VFS_FD_SQLITE) return VFS_ERR_INVAL;
    if (open_files[fd].lifetime == VFS_FD_FONT) return VFS_ERR_INVAL;
    open_files[fd].protect = on ? 1 : 0;
    return VFS_OK;
}

int vfs_fd_is_protected(int fd)
{
    if (fd < VFS_FIRST_FILE_FD || fd >= VFS_MAX_OPEN_FILES) return 0;
    if (!open_files[fd].in_use) return 0;
    return open_files[fd].protect;
}

int vfs_read_fd(int fd, void *buf, u32 size)
{
    int rc;
    VfsFile *f;

    if (fd == 0) {
        /* リダイレクト中ならリダイレクト先から読む */
        if (fd_is_redirected(0)) {
            return fd_redirect_read(0, buf, size);
        }
        return vfs_stdin_read(buf, size);
    }
    if (fd >= 1 && fd < VFS_FIRST_FILE_FD) return VFS_ERR_INVAL;

    if (fd < 0 || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    f = &open_files[fd];
    if (!f->in_use) return VFS_ERR_INVAL;
    if (f->lifetime == VFS_FD_FONT) return VFS_ERR_INVAL; /* lease 経由だけ */
    int done = ahead.dev && ahead.fd == fd ? ahead_end() : 0;
    rc = fd_resource_check(f);
    if (rc != VFS_OK) return rc;
    if ((f->mode & KAPI_O_ACCMODE) == O_WRONLY) return VFS_ERR_INVAL; /* 書き込み専用 */

    if (f->offset >= f->size) return 0; /* EOF */
    if (size > f->size - f->offset) {
        size = f->size - f->offset;
    }

    if (done && ahead.buf == buf && ahead.size == size && ahead.off == f->offset) rc = size;
    else rc = fd_read_backend(f, f->offset, buf, size);
    if (rc > 0) f->offset += rc;
    return rc;
}

int vfs_write_fd(int fd, const void *buf, u32 size)
{
    int rc;
    VfsFile *f;

    if (fd >= 1 && fd < VFS_FIRST_FILE_FD) {
        /* リダイレクト中ならリダイレクト先へ書く */
        if (fd_is_redirected(fd)) {
            return fd_redirect_write(fd, buf, size);
        }
        /* デフォルト: コンソール出力 */
        console_write((const char *)buf, size, ATTR_WHITE);
        return size;
    }
    if (fd == 0) return VFS_ERR_INVAL;

    if (fd < 0 || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    f = &open_files[fd];
    if (!f->in_use) return VFS_ERR_INVAL;
    if (f->lifetime == VFS_FD_FONT) return VFS_ERR_INVAL; /* lease 経由だけ */
    rc = fd_resource_check(f);
    if (rc != VFS_OK) return rc;
    if ((f->mode & KAPI_O_ACCMODE) == O_RDONLY) return VFS_ERR_INVAL; /* 読み込み専用 */

    u64 limit;
    rc = vfs_fd_limit(f, &limit);
    if (rc) return rc;
    if (size && f->offset >= limit) return OS32_ERR_OVERFLOW;
    if (size > limit - f->offset) size = limit - f->offset;

    if (f->has_ino || f->ops->write_at64 || f->ops->write_stream) {
        /* inode を持つ FS はパスを引き直さない (票 TASK_VFS_FD_PATH 欠陥 1:
         * 同じ名前に作り直したディレクトリを上書きした) */
        f->wrote = 1;
        rc = f->has_ino
           ? f->ops->ino->write(f->fs_ctx, f->ino, buf, size, f->offset)
           : f->ops->write_at64
           ? f->ops->write_at64(f->fs_ctx, f->path, buf, size, f->offset)
           : f->ops->write_stream(f->fs_ctx, f->path, buf, size, f->offset);
        if (rc > 0) {
            f->offset += rc;
            if (f->offset > f->size) {
                f->size = f->offset; /* サイズ拡張 */
            }
            return rc;
        }
        return rc;
    }
    return VFS_ERR_INVAL;
}

static int seek_checked(int fd, i64 offset, int whence, u64 *out, int narrow)
{
    VfsFile *f;
    u64 base, pos;
    int rc;
    if (!out) return VFS_ERR_INVAL;
    if (fd < 0 || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    f = &open_files[fd];
    if (!f->in_use) return VFS_ERR_INVAL;
    if (f->lifetime == VFS_FD_FONT) return VFS_ERR_INVAL; /* 位置を持たない */
    rc = fd_resource_check(f);
    if (rc != VFS_OK) return rc;

    if (whence == SEEK_SET) base = 0;
    else if (whence == SEEK_CUR) base = f->offset;
    else if (whence == SEEK_END) base = f->size;
    else return VFS_ERR_INVAL;

    if (offset < 0 && 0 - (u64)offset > base) return VFS_ERR_INVAL;
    u64 limit;
    rc = vfs_fd_limit(f, &limit);
    if (rc) return rc;
    pos = base + (u64)offset;
    if ((offset >= 0 && pos < base) || pos > limit ||
        (narrow && pos > S32_MAX)) return OS32_ERR_OVERFLOW;
    f->offset = pos;
    *out = pos;
    return VFS_OK;
}

int vfs_seek64(int fd, i64 offset, int whence, u64 *out)
{
    return seek_checked(fd, offset, whence, out, 0);
}

int vfs_lseek64(int fd, const OS32_Off64 *off, int whence, OS32_Off64 *out)
{
    u64 pos;
    if (!off || !out) return VFS_ERR_INVAL;
    if (fd == 0 && fd_redirect_ifmt(0, &fd) != OS_S_IFREG) return VFS_ERR_INVAL;
    int rc = vfs_seek64(fd, (i64)(((u64)off->hi << 32) | off->lo), whence, &pos);
    if (!rc) *out = (OS32_Off64){(u32)pos, (u32)(pos >> 32)};
    return rc;
}

int vfs_seek(int fd, int offset, int whence)
{
    u64 pos;
    int rc = seek_checked(fd, offset, whence, &pos, 1);
    return rc ? rc : (int)pos;
}

int vfs_tell(int fd)
{
    return vfs_seek(fd, 0, SEEK_CUR);
}

int vfs_get_size64(int fd, u64 *out)
{
    if (!out || fd < 0 || fd >= VFS_MAX_OPEN_FILES || !open_files[fd].in_use)
        return VFS_ERR_INVAL;
    int rc = fd_resource_check(&open_files[fd]);
    if (rc) return rc;
    VfsFile *f = &open_files[fd];
    if (f->has_ino && f->ops->ino->size) {
        u32 blocks;
        return f->ops->ino->size(f->fs_ctx, f->ino, out, &blocks);
    }
    *out = f->size;
    return VFS_OK;
}

u32 vfs_get_size(int fd)
{
    if (fd < 0 || fd >= VFS_MAX_OPEN_FILES || !open_files[fd].in_use) return 0;
    return (u32)open_files[fd].size;
}

int vfs_fstat(int fd, OS32_Stat *buf)
{
    VfsStat st;
    int rc = vfs_fstat_wide(fd, &st);
    return rc ? rc : vfs_stat_narrow(&st, buf);
}

int vfs_fstat64(int fd, OS32_Stat64 *buf, u32 size)
{
    VfsStat st;
    int rc = vfs_fstat_wide(fd, &st);
    return rc ? rc : vfs_stat_copy64(&st, buf, size);
}

int vfs_isatty(int fd)
{
    if (fd >= 0 && fd < VFS_FIRST_FILE_FD) {
        /* 「端末か」は「種別がキャラクタデバイスか」と同じ問い。判定は
         * fd_redirect_ifmt() 1 か所から引く — vfs_fstat も同じ関数を引くので、
         * 2 つの API が食い違えない ([C4]、票 TASK_FSTAT_REDIR §3-1)。 */
        return (fd_redirect_ifmt(fd, (int *)0) == OS_S_IFCHR) ? 1 : 0;
    }
    if (fd < 0 || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    if (!open_files[fd].in_use) return VFS_ERR_INVAL;
    
    return 0;
}

int vfs_fstat_wide(int fd, VfsStat *buf)
{
    if (!buf) return VFS_ERR_INVAL;

    if (fd >= 0 && fd < VFS_FIRST_FILE_FD) {
        /* 種別は vfs_isatty と**同じ 1 か所**から引く ([C4])。
         * 2026-09-17 まで無条件で S_IFCHR と答えていたので、`prog > file` の
         * 間だけ isatty と食い違っていた (票 TASK_FSTAT_REDIR §1)。 */
        int file_fd = -1;
        u16 ifmt = fd_redirect_ifmt(fd, &file_fd);
        int i;
        u8 *p;

        /* ファイルへ向いているなら**その実体**を答える。大きさ・時刻・
         * st_dev は開いている FD の経路をそのまま通るので、`stat <path>` と
         * `fstat 1` が同じ値になる。 */
        if (ifmt == OS_S_IFREG) {
            if (file_fd < VFS_FIRST_FILE_FD || file_fd >= VFS_MAX_OPEN_FILES) {
                /* fd_redirect_to_file は vfs_open に失敗したら
                 * FD_TARGET_FILE にしないので、ここには来ないはず。
                 * 来たら「答えられない」— 作り話をしない。 */
                return VFS_ERR_INVAL;
            }
            return vfs_fstat_wide(file_fd, buf);
        }

        /* コンソール (S_IFCHR) とパイプ (S_IFIFO)。どちらも実体を持たない */
        p = (u8 *)buf;
        for (i = 0; i < (int)sizeof(VfsStat); i++) p[i] = 0;

        buf->st_dev = 0;
        buf->st_ino = (u32)(fd + 1); /* Dummy inode */
        buf->st_mode = (u16)(ifmt | OS_S_IRUSR | OS_S_IWUSR | OS_S_IRGRP |
                             OS_S_IWGRP | OS_S_IROTH | OS_S_IWOTH); /* 0666 */
        buf->st_nlink = 1;

        /* 時刻は 0 (Unix epoch)。パイプの st_size も 0 — POSIX でも未規定で、
         * バッファの残量を返すと「これだけ読める」と誤解される。 */
        return VFS_OK;
    }

    if (fd < 0 || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    if (!open_files[fd].in_use) return VFS_ERR_INVAL;
    /* umount 後の FD は fs_ctx が解放済み。印を先に見る */
    {
        int rc = fd_resource_check(&open_files[fd]);
        if (rc != VFS_OK) return rc;
    }

    VfsFile *f = &open_files[fd];
    int rc;
    if (f->has_ino) rc = f->ops->ino->stat(f->fs_ctx, f->ino, buf);
    else if (f->ops->stat) rc = f->ops->stat(f->fs_ctx, f->path, buf);
    else return VFS_ERR_NOMOUNT;
    if (rc == VFS_OK) {
        buf->st_dev = f->dev;
        vfs_stat_blocks(f->ops, f->fs_ctx, buf);
    }
    return rc;
}

/* ======================================================================== */
/*  失効・使用中 (票 TASK_VFS_FD_PATH 方針 v3 / ラリー 3)                    */
/* ======================================================================== */

void vfs_fd_invalidate_ino(void *fs_ctx, u32 ino)
{
    int fd;
    if (!fs_ctx) return;
    for (fd = VFS_FIRST_FILE_FD; fd < VFS_MAX_OPEN_FILES; fd++) {
        VfsFile *f = &open_files[fd];
        if (f->in_use && f->has_ino && f->fs_ctx == fs_ctx && f->ino == ino)
            f->stale = 1;
    }
}

void vfs_fd_stale_mount(void *ctx)
{
    vfs_resource_stale_mount(ctx);
    int fd;
    if (!ctx) return;
    for (fd = VFS_FIRST_FILE_FD; fd < VFS_MAX_OPEN_FILES; fd++) {
        VfsFile *f = &open_files[fd];
        if (f->in_use && f->fs_ctx == ctx) f->stale = 1;
    }
}

void vfs_fd_invalidate_mount(void *fs_ctx)
{
    int fd;
    if (!fs_ctx) return;
    ahead_end();
    for (fd = VFS_FIRST_FILE_FD; fd < VFS_MAX_OPEN_FILES; fd++) {
        VfsFile *f = &open_files[fd];
        if (f->in_use && f->fs_ctx == fs_ctx) {
            f->stale = 1;
            /* 解放される fs_ctx を持ち続けない (同じ番地に次のマウントが
             * 来ても取り違えない) */
            f->fs_ctx = (void *)0;
            f->ops = 0; /* No module table pointer survives unmount. */
        }
    }
}

int vfs_fd_backing_stale(int fd)
{
    if (fd < VFS_FIRST_FILE_FD || fd >= VFS_MAX_OPEN_FILES) return 0;
    VfsFile *f = &open_files[fd];
    if (!f->in_use) return 0;
    if (f->stale) return 1;
    if (!f->ops->resource_check) return vfs_ctx_backing_stale(f->fs_ctx);
    return fd_resource_check(f) == VFS_ERR_STALE;
}

int vfs_fd_is_stale(int fd)
{
    if (fd < VFS_FIRST_FILE_FD || fd >= VFS_MAX_OPEN_FILES) return 0;
    if (!open_files[fd].in_use) return 0;
    return open_files[fd].stale;
}

int vfs_fd_set_sqlite_db(int fd)
{
    if (fd < VFS_FIRST_FILE_FD || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    if (!open_files[fd].in_use) return VFS_ERR_INVAL;
    open_files[fd].sqlite_db = 1;
    return VFS_OK;
}

/* 名前の 1 バイトを、その FS の比較規則で畳む (Codex 実装レビュー ラリー 1 の
 * B4)。name_fold を持たない FS (ext2) はバイトのまま = 区別する */
static u8 name_key(const VfsOps *ops, char c)
{
    return (ops && ops->name_fold) ? ops->name_fold((u8)c) : (u8)c;
}

/* a が b そのもの、または b の祖先ディレクトリなら 1 (どちらも同じマウントの
 * 正規化済み相対名、比較は ops の名前規則) */
static int rel_covers(const VfsOps *ops, const char *a, const char *b)
{
    int i = 0;
    while (a[i] && b[i] && name_key(ops, a[i]) == name_key(ops, b[i])) i++;
    if (a[i] != '\0') return 0;
    return b[i] == '\0' || b[i] == '/';
}

int vfs_fd_set_pinned(int fd, int on)
{
    if (fd < VFS_FIRST_FILE_FD || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    VfsFile *f = &open_files[fd];
    if (!f->in_use || f->lifetime == VFS_FD_FONT) return VFS_ERR_INVAL;
    if (on) {
        if (f->stale || f->pinned) return VFS_ERR_BUSY;
        for (int i = VFS_FIRST_FILE_FD; i < VFS_MAX_OPEN_FILES; i++) {
            VfsFile *other = &open_files[i];
            if (!other->in_use || !other->pinned || other->stale ||
                other->fs_ctx != f->fs_ctx || other->lifetime == VFS_FD_FONT ||
                !((f->mode | other->mode) & (O_RDWR | O_WRONLY))) continue;
            if (f->has_ino ? other->has_ino && f->ino == other->ino :
                rel_covers(f->ops, f->path, other->path)) return VFS_ERR_BUSY;
        }
    }
    f->pinned = on != 0;
    return VFS_OK;
}

/* rel が「DB 名 + "-journal"」そのものなら 1。ジャーナルは DB と同じ
 * ディレクトリに置かれるので、祖先は rel_covers(rel, DB) で判定済み */
static int rel_is_journal(const VfsOps *ops, const char *rel, const char *db)
{
    static const char sfx[] = "-journal";
    int i = 0, j;
    while (db[i] && rel[i] && name_key(ops, rel[i]) == name_key(ops, db[i])) i++;
    if (db[i] != '\0') return 0;
    for (j = 0; sfx[j] && rel[i + j] &&
                name_key(ops, rel[i + j]) == name_key(ops, sfx[j]); j++) { }
    return sfx[j] == '\0' && rel[i + j] == '\0';
}

int vfs_fd_rename_busy(void *fs_ctx, const char *rel_old, const char *rel_new)
{
    int fd;
    if (!fs_ctx) return 0;
    for (fd = VFS_FIRST_FILE_FD; fd < VFS_MAX_OPEN_FILES; fd++) {
        const VfsFile *f = &open_files[fd];
        /* **失効 (stale) した FD も見る** (Codex 実装レビュー ラリー 1 の B3)。
         * unlink で FD が失効しても SQLite 接続は開いたままで、ジャーナルを
         * 開いた時の名前で作り・消す。接続が閉じる (FD が解放される) まで
         * DB・ジャーナル・祖先の付け替えを断る。umount の失効は fs_ctx を
         * 外すので、ここで一致しない (別のマウントの話になる)。 */
        if (!f->in_use || !f->sqlite_db || f->fs_ctx != fs_ctx) continue;
        if (rel_covers(f->ops, rel_old, f->path) ||
            rel_is_journal(f->ops, rel_old, f->path))
            return 1;
        if (rel_new && (rel_covers(f->ops, rel_new, f->path) ||
                        rel_is_journal(f->ops, rel_new, f->path)))
            return 1;
    }
    return 0;
}

int vfs_fd_pinned_busy(void *fs_ctx, int has_ino, u32 ino, const char *rel)
{
    int fd;
    if (!fs_ctx) return 0;
    for (fd = VFS_FIRST_FILE_FD; fd < VFS_MAX_OPEN_FILES; fd++) {
        const VfsFile *f = &open_files[fd];
        if (!f->in_use || !f->pinned || f->stale || f->fs_ctx != fs_ctx) continue;
        if (f->has_ino) {
            if (has_ino && f->ino == ino) return 1;
        } else if (rel && rel_covers(f->ops, rel, f->path)) {
            return 1;   /* パスで動く FS: 名前か祖先が動けば見失う
                         * (比較は FS の名前規則、FAT は大文字小文字を区別しない) */
        }
    }
    return 0;
}

/* レガシー shell_print 互換ラッパー (Phase 2) */
void vfs_sys_compat_shell_print(const char *s, u8 attr)
{
    (void)attr;
    /* 互換機能として常に FD=1(標準出力) へ流し込む。色指定は無視される */
    if (!s) return;
    vfs_write_fd(1, s, kstrlen(s));
}

/* SQLite uses these only in the existing non-reentrant normal context. */
int vfs_sqlite_backend(const char *path)
{
    char rel[VFS_MAX_PATH], resolved[VFS_MAX_PATH];
    void *ctx;
    VfsOps *ops;
    int rc = vfs_resolve_path(path, resolved, sizeof(resolved));
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel, sizeof(rel), &ctx);
    if (!ops) return VFS_ERR_NOMOUNT;
    return ops->sqlite ? ops->sqlite->kind : VFS_SQLITE_UNSUPPORTED;
}

int vfs_sqlite_writable(const char *path)
{
    char rel[VFS_MAX_PATH], resolved[VFS_MAX_PATH];
    void *ctx;
    VfsOps *ops;
    int rc = vfs_resolve_path(path, resolved, sizeof(resolved));
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel, sizeof(rel), &ctx);
    if (!ops) return VFS_ERR_NOMOUNT;
    if (!ops->sqlite || !ops->sqlite->writable) return VFS_ERR_ROFS;
    return ops->sqlite->writable(ctx);
}

int vfs_sqlite_fd_identity(int fd, VfsSqliteIdentity *out)
{
    VfsFile *f;
    if (!out || fd < VFS_FIRST_FILE_FD || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    f = &open_files[fd];
    if (!f->in_use || f->stale) return VFS_ERR_STALE;
    if (!f->ops->sqlite || !f->mount_generation) return VFS_ERR_NOSYS;
    out->mount_generation = f->mount_generation;
    out->kind = f->ops->sqlite->kind;
    out->readonly = !(f->mode & (O_RDWR | O_WRONLY));
    if (!f->has_ino) return VFS_ERR_NOSYS;
    out->file_id = f->ino;
    return VFS_OK;
}

int vfs_sqlite_claim_main(int fd)
{
    VfsSqliteIdentity id;
    int i, rc = vfs_sqlite_fd_identity(fd, &id);
    if (rc != VFS_OK) return rc;
    for (i = VFS_FIRST_FILE_FD; i < VFS_MAX_OPEN_FILES; i++) {
        VfsFile *f = &open_files[i];
        /* Include stale/quarantined/parked FDs until close completes. */
        if (i != fd && f->in_use && f->sqlite_main &&
            f->mount_generation == id.mount_generation && f->ino == id.file_id) {
            return VFS_ERR_BUSY;
        }
    }
    open_files[fd].ino = id.file_id;
    open_files[fd].sqlite_main = 1;
    return VFS_OK;
}

int vfs_resize_fd(int fd, u32 size)
{
    VfsFile *f;
    int rc;
    if (fd < VFS_FIRST_FILE_FD || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    f = &open_files[fd];
    if (!f->in_use) return VFS_ERR_STALE;
    if (f->lifetime == VFS_FD_FONT) return VFS_ERR_INVAL;
    if (f->stale) return VFS_ERR_STALE;
    if (!(f->mode & (O_RDWR | O_WRONLY))) return VFS_ERR_ROFS;
    if (!f->has_ino || !f->ops->sqlite || !f->ops->sqlite->resize)
        return VFS_ERR_NOSYS;
    f->wrote = 1;
    rc = f->ops->sqlite->resize(f->fs_ctx, f->ino, size);
    if (rc == VFS_OK) f->size = size;
    return rc;
}

int vfs_sync_fd(int fd)
{
    VfsFile *f;
    if (fd < VFS_FIRST_FILE_FD || fd >= VFS_MAX_OPEN_FILES) return VFS_ERR_INVAL;
    f = &open_files[fd];
    if (!f->in_use) return VFS_ERR_STALE;
    if (f->lifetime == VFS_FD_FONT) return VFS_ERR_INVAL;
    if (f->stale) return VFS_ERR_STALE;
    int rc = f->ops->sync ? f->ops->sync(f->fs_ctx) : VFS_ERR_NOSYS;
    return rc ? rc : vfs_ctx_flush(f->fs_ctx);
}
