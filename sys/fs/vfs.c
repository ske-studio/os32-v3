/* ======================================================================== */
/*  VFS.C — 仮想ファイルシステム ディスパッチャ                                */
/*                                                                          */
/*  各FSドライバ(ext2, fat等)への呼び出しを仲介し、                           */
/*  パス文字列ベースの統一APIを提供する。                                    */
/*                                                                          */
/*  マルチインスタンス対応: MountPointがfs_ctxを保持し、                     */
/*  各ディスパッチ関数がFSドライバにコンテキストを渡す。                     */
/* ======================================================================== */

#include "config.h"
#include "install_access.h"
#include "dev.h"
#include "loop_contract.h"    /* LOOP_MAX_SLOTS */
#include "vfs_device.h"
#include "platform_hd_drive.h"
#include "vfs.h"
#include "os32_kapi_shared.h" /* O_RDONLY, SEEK_SET 等 */
#include "kstring.h"
#include "console.h"
#include "kprintf.h"

#ifndef ATTR_WHITE
#define ATTR_WHITE   TATTR_WHITE
#endif

/* ======== 内部ユーティリティ ======== */
/* 文字列関数は kstring.h (kstrcmp, kstrlen, kstrncpy) に統一 */

/* ======== カレントディレクトリ ======== */

static char cwd[VFS_MAX_PATH] = "/";

const char *vfs_cwd(void) { return cwd; }

int vfs_chdir(const char *path)
{
    char resolved[VFS_MAX_PATH];
    int kind;
    kind = vfs_resolve_path(path, resolved, VFS_MAX_PATH);
    if (kind != VFS_OK) return kind;

    /* 実在するディレクトリだけ受け付ける。以前は検証なしに cwd を書き換えて
     * いたので `cd /nonexistent` が成功して見え、以後の相対パスが全部壊れた */
    char rel[VFS_MAX_PATH];
    void *ctx;
    VfsOps *ops = vfs_route(resolved, rel, sizeof(rel), &ctx);
    if (!ops) return VFS_ERR_NOMOUNT;
    kind = vfs_path_prepare(ops, ctx);
    if (kind != VFS_OK) return kind;
    kind = vfs_path_kind(resolved);
    if (kind < 0) return kind;
    if (kind != VFS_KIND_DIR) return VFS_ERR_NOTDIR;

    kstrncpy(cwd, resolved, VFS_MAX_PATH);
    /* 末尾に / を保証 */
    {
        int len = (int)kstrlen(cwd);
        if (len > 0 && cwd[len - 1] != '/') {
            if (len < VFS_MAX_PATH - 2) { cwd[len] = '/'; cwd[len + 1] = '\0'; }
        }
    }
    return VFS_OK;
}

/* パスの正規化: 相対パス→絶対パス。
 *
 * **切り詰めずに断る** (票 TASK_VFS_FD_PATH 方針 v2 の 8 / v3 の追記)。
 * 以前は 256 バイトの作業領域へ kstrncpy / kstrncat で**切り詰めてから**
 * 正規化し、要素表 (VFS_MAX_PATH_DEPTH) から溢れた要素は黙って捨てていた。
 * `/` + `a`×254 + `X` と `…Y` が同じ名前に解決され、書き込み・削除・rename が
 * 別の対象へ作用し得た。深い `mkdir -p` は捨てた要素の手前を作り直して
 * EXIST で成功に見えた。
 *
 *   - 入力は**コピーの前に**長さを見る (NUL 抜き VFS_MAX_PATH - 1 まで)
 *   - 相対パスは cwd + "/" + 入力を大きい作業領域で正規化してから、**結果**の
 *     長さで判定する (cwd が長くても `..` で戻る入力は通る)
 *   - 要素表は積み上げの時点で見る — 32 個を保持しているところへ 33 個目を
 *     積もうとしたら断る (正規化後の数ではない。溢れた後の `..` が保持済みの
 *     要素を消して別の名前になるのを防ぐ)
 *   - 要素 1 つが 255 バイトを超えるのも断る */
#define VFS_NAME_MAX 255
/* cwd (NUL 込み VFS_MAX_PATH) + "/" + 入力 (NUL 込み VFS_MAX_PATH)。VFS は
 * 非再入 (呼び手の約束) なので static に置き、カーネルスタックを使わない。 */
static char resolve_tmp[VFS_MAX_PATH * 2 + 1];

/* Before discarding a component via . or .., reject an existing non-directory.
 * Otherwise /file/../other becomes /other before the FS can reject file.
 * Preserve resource errors; keep lexical normalization for other stat failures
 * (e.g. invalid names that disappear via ..). Route
 * directly: vfs_stat would recurse into this resolver and overwrite its tmp. */
static int vfs_check_dot_prefix(const char **parts, const int *lengths, int count,
                                int continuing)
{
    char prefix[sizeof(resolve_tmp)], rel[sizeof(resolve_tmp)];
    VfsStat st;
    VfsOps *ops;
    void *ctx;
    int i, j, n = 0, rc;

    if (count == 0) return VFS_OK;
    for (i = 0; i < count; i++) {
        prefix[n++] = '/';
        for (j = 0; j < lengths[i]; j++) prefix[n++] = parts[i][j];
    }
    prefix[n] = '\0';
    ops = vfs_route(prefix, rel, sizeof(rel), &ctx);
    if (!ops || !ops->stat) return VFS_OK;
    rc = continuing ? vfs_resource_prepare(ops, ctx) : vfs_path_prepare(ops, ctx);
    if (rc != VFS_OK) return rc;
    rc = ops->stat(ctx, rel, &st);
    if (rc == OS32_ERR_HOSTDOWN || rc == VFS_ERR_STALE) return rc;
    if (rc != VFS_OK) return VFS_OK;
    if ((st.st_mode & OS_S_IFMT) != OS_S_IFDIR) return VFS_ERR_NOTDIR;
    return VFS_OK;
}

static int resolve_path(const char *input, char *output, int out_size, int continuing)
{
    char *tmp = resolve_tmp;
    const char *parts[VFS_MAX_PATH_DEPTH];
    int part_len[VFS_MAX_PATH_DEPTH];
    int num_parts = 0;
    int i, p, o, in_len, t;

    /* out_size<=0 の u32 キャストは巨大長に化ける */
    if (!output || out_size <= 0) return VFS_ERR_INVAL;
    output[0] = '\0';

    if (!input || !input[0]) {
        if ((int)kstrlen(cwd) + 1 > out_size) return VFS_ERR_NAMETOOLONG;
        kstrncpy(output, cwd, (u32)out_size);
        return VFS_OK;
    }

    /* コピーの前に長さを見る。上限まで数えて NUL が無ければ断る
     * (上限の先を読まない) */
    for (in_len = 0; in_len < VFS_MAX_PATH && input[in_len]; in_len++) { }
    if (in_len >= VFS_MAX_PATH) return VFS_ERR_NAMETOOLONG;

    t = 0;
    if (input[0] != '/') {
        /* cwd + "/" + input。作業領域は両方の最大が入る大きさ */
        const char *c = cwd;
        while (*c) tmp[t++] = *c++;
        if (t > 0 && tmp[t - 1] != '/') tmp[t++] = '/';
    }
    for (i = 0; i < in_len; i++) tmp[t++] = input[i];
    tmp[t] = '\0';

    p = 0;
    while (tmp[p] != '\0') {
        int start, len;
        char c;

        if (tmp[p] == '/') { p++; continue; }

        start = p;
        while (tmp[p] != '/' && tmp[p] != '\0') p++;

        len = p - start;
        c = tmp[p];
        tmp[p] = '\0';

        if ((len == 1 && tmp[start] == '.') ||
            (len == 2 && tmp[start] == '.' && tmp[start + 1] == '.')) {
            int rc = vfs_check_dot_prefix(parts, part_len, num_parts, continuing);
            if (rc != VFS_OK) return rc;
        }
        if (len == 1 && tmp[start] == '.') {
            /* nop */
        } else if (len == 2 && tmp[start] == '.' && tmp[start+1] == '.') {
            if (num_parts > 0) num_parts--;
        } else {
            if (len > VFS_NAME_MAX) return VFS_ERR_NAMETOOLONG;
            /* 33 個目を積もうとした時点で断る (黙って捨てない) */
            if (num_parts >= VFS_MAX_PATH_DEPTH) return VFS_ERR_NAMETOOLONG;
            parts[num_parts] = &tmp[start];
            part_len[num_parts] = len;
            num_parts++;
        }

        if (c == '\0') break;
        p++;
    }

    /* 組み立ても切り詰めない。溢れるなら output を空にして断る */
    o = 1;
    for (i = 0; i < num_parts; i++) {
        o += part_len[i] + ((i < num_parts - 1) ? 1 : 0);
    }
    if (o + 1 > out_size) return VFS_ERR_NAMETOOLONG;

    output[0] = '/';
    o = 1;
    for (i = 0; i < num_parts; i++) {
        int j;
        for (j = 0; j < part_len[i]; j++) output[o++] = parts[i][j];
        if (i < num_parts - 1) output[o++] = '/';
    }
    output[o] = '\0';
    return VFS_OK;
}

int vfs_resolve_path(const char *input, char *output, int out_size)
{
    return resolve_path(input, output, out_size, 0);
}

/* 末尾の "/" を落とした後の最終要素が "." か ".." か (票 TASK_VFS_FD_PATH
 * 方針 v2 の 10)。rmdir / rename (両引数) / unlink / mkdir は正規化の**前**に
 * これを見て INVAL で断る。正規化すると `rmdir a/.` が `a` 自体を消し、
 * `mkdir a/..` が親の EXIST になる — POSIX も最終要素の `.` / `..` は断る。
 * 上限を超える長さは見ない (resolver が NAMETOOLONG で断る)。 */
static int vfs_last_is_dot(const char *path)
{
    int n, s, len;
    if (!path) return 0;
    for (n = 0; n < VFS_MAX_PATH && path[n]; n++) { }
    if (n >= VFS_MAX_PATH) return 0;
    while (n > 0 && path[n - 1] == '/') n--;
    s = n;
    while (s > 0 && path[s - 1] != '/') s--;
    len = n - s;
    return (len == 1 && path[s] == '.') ||
           (len == 2 && path[s] == '.' && path[s + 1] == '.');
}

/* ======== FSプラグイン登録 ======== */

static VfsOps *fs_registry[VFS_MAX_FS];
static int num_fs = 0;

int vfs_register_fs(VfsOps *ops)
{
    if (!ops || !ops->name) return VFS_ERR_INVAL;
    for (int i = 0; i < num_fs; i++)
        if (fs_registry[i] == ops) return VFS_ERR_EXIST;
    if (num_fs == VFS_MAX_FS) return VFS_ERR_FULL;
    fs_registry[num_fs++] = ops;
    return VFS_OK;
}

/* ======== VFSグローバル状態 ======== */

/* VFS_DEV_* と VFS_MOUNT_DEV_* は sys/fs/vfs.h が正典 (FS ドライバも参照する)。 */

typedef struct {
    int in_use;
    int usr;
    char prefix[VFS_MAX_PATH];
    VfsOps *ops;
    void *fs_ctx;           /* FSドライバ固有のインスタンスコンテキスト */
    int dev_type;
    int dev_id;
    u32 part_start, part_sectors;
    u32 generation;
    int refresh_pending;
    u32 resource_generation;
    int resource_valid;
    char dev_name[VFS_MAX_DEVNAME];
} MountPoint;

static MountPoint mounts[VFS_MAX_FS];
static u32 mount_generation;

/* Backend/FD notifications retain the outer mount and schedule a later refresh. */
void vfs_resource_stale_mount(void *ctx)
{
    for (int i = 0; i < VFS_MAX_FS; i++)
        if (mounts[i].in_use && mounts[i].fs_ctx == ctx) {
            mounts[i].refresh_pending = 1;
            mounts[i].resource_valid = 0;
        }
}

int vfs_resource_prepare(VfsOps *ops, void *ctx)
{
    MountPoint *mnt = 0;
    u32 generation;
    int rc;
    if (!ops->resource_check) return VFS_OK;
    for (int i = 0; i < VFS_MAX_FS; i++)
        if (mounts[i].in_use && mounts[i].fs_ctx == ctx && mounts[i].ops == ops) {
            mnt = &mounts[i];
            break;
        }
    if (!mnt) return VFS_ERR_NOMOUNT;
    if (mnt->refresh_pending && ops->resource_refresh) {
        rc = ops->resource_refresh(ctx);
        if (rc != VFS_OK) return rc;
        mnt->refresh_pending = 0;
        mnt->resource_valid = 0;
    }
    rc = ops->resource_check(ctx, &generation);
    if (rc == VFS_ERR_STALE) vfs_fd_stale_mount(ctx);
    if (rc != VFS_OK) return rc;
    if (mnt->resource_valid && generation != mnt->resource_generation) {
        vfs_fd_stale_mount(ctx);
        return VFS_ERR_STALE;
    }
    mnt->resource_generation = generation;
    mnt->resource_valid = 1;
    return VFS_OK;
}

int vfs_path_prepare(VfsOps *ops, void *ctx)
{
    if (ops->path_probe) {
        int rc = ops->path_probe(ctx);
        /* STALE has scheduled a refresh. Rebuild the PVD once, before
         * taking the generation snapshot for this operation. */
        if (rc && rc != VFS_ERR_STALE) return rc;
    }
    return vfs_resource_prepare(ops, ctx);
}

/* ======== マウントの検索とパスの分離 ======== */

/* 末尾の '/' を除いた長さ。ルートの '/' は残す。 */
static int vfs_prefix_length(const char *prefix)
{
    int len = (int)kstrlen(prefix);
    while (len > 1 && prefix[len - 1] == '/') len--;
    return len;
}

static const char *const usr_names[] = { SYS_USR_NAMES, 0 };
static vfs_usr_rule usr_rule;

void vfs_set_usr_rule(vfs_usr_rule rule)
{
    usr_rule = rule;
}

static int usr_match(const char *path)
{
    for (int i = 0; usr_names[i]; i++) {
        int n = kstrlen(usr_names[i]);
        if (!kstrncmp(path, usr_names[i], n) && (!path[n] || path[n] == '/'))
            return n;
    }
    return 0;
}

static MountPoint *vfs_find_mount(const char *path, const char **out_relpath)
{
    int i, match_len;
    int best_idx = -1;
    int best_len = -1, offset = 0;

    for (i = 0; i < VFS_MAX_FS; i++) {
        if (!mounts[i].in_use) continue;
        
        match_len = vfs_prefix_length(mounts[i].prefix);
        if (mounts[i].usr) {
            int root = match_len - 4;
            if (kstrncmp(path, mounts[i].prefix, root)) continue;
            int n = usr_match(path + root);
            if (n && root + n > best_len) {
                best_len = root + n;
                best_idx = i;
                offset = root;
            }
            continue;
        }
        if (match_len == 1 && mounts[i].prefix[0] == '/') {
            if (best_len < 1) { best_len = 1; best_idx = i; }
        } else {
            int j = 0;
            while (j < match_len && path[j] == mounts[i].prefix[j]) j++;
            if (j == match_len && (path[j] == '/' || path[j] == '\0')) {
                if (match_len >= best_len) { best_len = match_len; best_idx = i; }
            }
        }
    }

    if (best_idx >= 0) {
        const struct install_medium *medium = platform_install_medium();
        u32 unit;
        if (platform_install_medium() && mounts[best_idx].dev_type == VFS_DEV_HD &&
            medium->view_unit(mounts[best_idx].dev_id, &unit) &&
            !install_mount_visible(unit)) return 0;
        if (out_relpath) {
            *out_relpath = path + (mounts[best_idx].usr ? offset : best_len);
            if (**out_relpath == '/') (*out_relpath)++; 
        }
        return &mounts[best_idx];
    }
    return (MountPoint *)0;
}

VfsOps *vfs_route(const char *path, char *rel_out, int max_rel, void **ctx_out)
{
    const char *rel_ptr;
    MountPoint *mnt;

    if (!rel_out || max_rel <= 0) return (VfsOps *)0;

    mnt = vfs_find_mount(path, &rel_ptr);
    if (!mnt) {
        if (ctx_out) *ctx_out = (void *)0;
        return (VfsOps *)0;
    }

    if (*rel_ptr == '\0') {
        kstrncpy(rel_out, "/", (u32)max_rel);
    } else {
        if (*rel_ptr != '/') {
            rel_out[0] = '/';
            kstrncpy(rel_out + 1, rel_ptr, (u32)(max_rel - 1));
        } else {
            kstrncpy(rel_out, rel_ptr, (u32)max_rel);
        }
    }
    if (ctx_out) *ctx_out = mnt->fs_ctx;
    return mnt->ops;
}

/* vfs_route が返した相対パスがマウント点そのもの ("/") か。
 * vfs_resolve_path が末尾の "/" と "//" と "." を畳むので、"/hd0"・"/hd0/"・
 * "/hd0/." はどれもここで "/" になる。 */
static int vfs_rel_is_root(const char *rel_path)
{
    return rel_path[0] == '/' && rel_path[1] == '\0';
}

static int vfs_entry(void *ctx, const char *rel)
{
    if (vfs_rel_is_root(rel)) return 1;
    int n = usr_match(rel);
    if (!n || rel[n]) return 0;
    for (int i = 0; i < VFS_MAX_FS; i++)
        if (mounts[i].in_use && mounts[i].fs_ctx == ctx) return mounts[i].usr;
    return 0;
}

/* ======== デバイス名パース ======== */

static const struct vfs_device_name *device_names;
static unsigned device_name_count;

void vfs_device_names_register(const struct vfs_device_name *rows, unsigned n)
{
    device_names = rows;
    device_name_count = n;
}

int vfs_dev_parse(const char *name, int *dev_type, int *dev_id)
{
    unsigned i;
    for (i = 0; i < device_name_count; i++) {
        const struct vfs_device_name *row = &device_names[i];
        unsigned len = 0;
        int id = row->first;
        while (row->prefix[len] && name[len] == row->prefix[len]) len++;
        if (row->prefix[len]) continue;
        if (row->mode == VFS_NAME_DIGIT_PREFIX || row->mode == VFS_NAME_DIGIT_EXACT) {
            if (name[len] < '0' || name[len] > '9') continue;
            if (row->mode == VFS_NAME_DIGIT_EXACT && name[len + 1]) continue;
            id = name[len] - '0';
            if (id < row->first || id - row->first >= row->count) continue;
        } else if (row->mode == VFS_NAME_EXACT && name[len]) {
            continue;
        }
        if (row->type == VFS_DEV_HD && row->mode == VFS_NAME_DIGIT_PREFIX && name[len + 1]) {
            int part = hd_partition_number(name + len + 1);
            if (part < 0) return VFS_ERR_INVAL;
            id = OS32_DRV_HDPART(id, part);
        }
        *dev_type = row->type;
        *dev_id = id;
        return VFS_OK;
    }
    return VFS_ERR_INVAL;
}

/* ======== VFS 公開API ======== */

/* prefix が同じ場所か (末尾の `/` を除いて比べる。"/" 自身はそのまま) */
static int vfs_prefix_same(const char *a, const char *b)
{
    int la = vfs_prefix_length(a), lb = vfs_prefix_length(b), i;
    if (la != lb) return 0;
    for (i = 0; i < la; i++) if (a[i] != b[i]) return 0;
    return 1;
}

int vfs_part_busy(int unit, u32 start, u32 sectors)
{
    if (!sectors) return -1;
    for (int i = 0; i < VFS_MAX_FS; i++) {
        const MountPoint *m = &mounts[i];
        if (!m->in_use || m->dev_type != VFS_DEV_HD || !m->part_sectors ||
            VFS_HD_UNIT(m->dev_id) != unit) continue;
        if (start < m->part_start ? m->part_start - start < sectors :
            start - m->part_start < m->part_sectors) return i;
    }
    return -1;
}

const char *vfs_part_prefix(int slot)
{
    if ((unsigned)slot >= VFS_MAX_FS || !mounts[slot].in_use) return 0;
    return mounts[slot].prefix;
}

static int vfs_register_mount(const char *prefix, const char *dev_name, const char *fstype,
                              const struct install_access *access, int usr)
{
    int dev_type, dev_id, rc, i, slot;
    VfsOps *ops = (VfsOps *)0;
    void *fs_ctx;

    if (!prefix || !dev_name || !fstype) return VFS_ERR_INVAL;
    /* prefix は切り詰めて登録しない (票 TASK_VFS_FD_PATH v3 の追記)。
     * 切り詰めた prefix は別の場所にマウントされたことになる */
    for (i = 0; i < VFS_MAX_PATH && prefix[i]; i++) { }
    if (i >= VFS_MAX_PATH) return VFS_ERR_NAMETOOLONG;

    rc = vfs_dev_parse(dev_name, &dev_type, &dev_id);
    if (rc != VFS_OK) return VFS_ERR_INVAL;

    for (i = 0; i < num_fs; i++)
        if (!kstrcmp(fstype, fs_registry[i]->name)) break;
    if (i == num_fs) return VFS_ERR_INVAL;

    /* 同じ prefix の二重登録も断る (票 TASK_SERIAL_HOSTFS §1-v2 B-4')。
     * 以前は (ops, dev) しか見ていなかったので、`/host` に HostDrv が居る
     * ところへ別の FS を重ねられ、どちらが引かれるかは表の順で決まっていた。
     * 末尾の `/` の有無は同じ場所として比べる。 */
    for (i = 0; i < VFS_MAX_FS; i++) {
        if (mounts[i].in_use && vfs_prefix_same(mounts[i].prefix, prefix))
            return VFS_ERR_EXIST;
    }

    /* dev_type を dev_id の上位バイトにエンコードして渡す。FS ドライバは
     * VFS_MOUNT_DEV_TYPE() で自分が扱える種別かを必ず確かめること。 */
    if (mount_generation == U32_MAX) return VFS_ERR_FULL;

    /* 同じ実デバイスを二重マウントさせない。ext2 は 1 デバイスにつき
     * 1 コンテキストしか整合しない — 2 つ目のコンテキストはマウント時の
     * スーパーブロックを抱えたまま vfs_sync() で書き戻し、1 つ目が書いた
     * 正しい空き数を巻き戻す (2026-09-10)。 */
    fs_ctx = 0;
    for (i = 0; i < num_fs; i++) {
        ops = fs_registry[i];
        if (kstrcmp(fstype, ops->name)) continue;
        for (int j = 0; j < VFS_MAX_FS; j++) {
            if (mounts[j].in_use && (mounts[j].ops == ops || dev_type == VFS_DEV_USB) &&
                mounts[j].dev_type == dev_type && mounts[j].dev_id == dev_id)
                return VFS_ERR_EXIST;
        }
        Device *dev = dev_find(dev_name);
        if (dev_type == VFS_DEV_USB && !dev) return VFS_ERR_IO;
        dev_block_ioctl(dev, DEV_BLOCK_MOUNTED, 0);
        fs_ctx = ops->mount(VFS_MOUNT_DEV_ENCODE(dev_type, dev_id));
        if (fs_ctx) break;
        dev_block_ioctl(dev, DEV_BLOCK_UNMOUNTED, 0);
    }
    if (!fs_ctx) return VFS_ERR_IO;
    u32 start = 0, sectors = 0;
    if (dev_type == VFS_DEV_HD && ops->part_range) {
        ops->part_range(fs_ctx, &start, &sectors);
        if (vfs_part_busy(VFS_HD_UNIT(dev_id), start, sectors) >= 0) {
            ops->umount(fs_ctx);
            dev_block_ioctl(dev_find(dev_name), DEV_BLOCK_UNMOUNTED, 0);
            return VFS_ERR_EXIST;
        }
    }

    slot = -1;
    for (i = 0; i < VFS_MAX_FS; i++) {
        if (!mounts[i].in_use) { slot = i; break; }
    }
    if (slot < 0) {
        ops->umount(fs_ctx);
        dev_block_ioctl(dev_find(dev_name), DEV_BLOCK_UNMOUNTED, 0);
        return VFS_ERR_NOSPC;
    }

    if (usr) {
        VfsStat st;
        for (i = 0; usr_names[i]; i++) {
            rc = ops->stat(fs_ctx, usr_names[i], &st);
            if (rc == VFS_ERR_NOTFOUND)
                rc = ops->mkdir(fs_ctx, usr_names[i]);
            else if (!rc && (st.st_mode & OS_S_IFMT) != OS_S_IFDIR)
                rc = VFS_ERR_NOTDIR;
            if (rc) {
                ops->umount(fs_ctx);
                dev_block_ioctl(dev_find(dev_name), DEV_BLOCK_UNMOUNTED, 0);
                return rc;
            }
        }
    }
    unsigned flags = 0;
    if (platform_install_medium() && access && install_mount_lock(access, &flags)) {
        ops->umount(fs_ctx);
        dev_block_ioctl(dev_find(dev_name), DEV_BLOCK_UNMOUNTED, 0);
        return OS32_ERR_STALE;
    }
    mounts[slot].usr = usr;
    mounts[slot].refresh_pending = 0;
    mounts[slot].resource_valid = 0;
    mounts[slot].generation = ++mount_generation;
    mounts[slot].in_use = 1;
    kstrncpy(mounts[slot].prefix, prefix, VFS_MAX_PATH);
    mounts[slot].ops = ops;
    mounts[slot].fs_ctx = fs_ctx;
    mounts[slot].dev_type = dev_type;
    mounts[slot].dev_id = dev_id;
    mounts[slot].part_start = start;
    mounts[slot].part_sectors = sectors;
    kstrncpy(mounts[slot].dev_name, dev_name, VFS_MAX_DEVNAME);

    kstrncpy(cwd, "/", VFS_MAX_PATH);
    if (platform_install_medium() && access) install_mount_unlock(flags);
    return VFS_OK;
}

int vfs_mount(const char *prefix, const char *dev_name, const char *fstype)
{
    const struct install_medium *medium = platform_install_medium();
    struct install_access access;
    int type, id, rc;
    u32 unit;
    int usr = 0;
    if (usr_rule && prefix && dev_name && fstype && !kstrcmp(fstype, "ext2")) {
        int n = vfs_prefix_length(prefix);
        if (n >= 4 && n < VFS_MAX_PATH && !kstrncmp(prefix + n - 4, "/usr", 4)) {
            usr = usr_rule(prefix, n - 4, dev_name);
            if (usr < 0) return usr;
        }
    }
    if (!platform_install_medium() || !dev_name || vfs_dev_parse(dev_name, &type, &id) ||
        type != VFS_DEV_HD || !medium->view_unit(id, &unit))
        return vfs_register_mount(prefix, dev_name, fstype, 0, usr);
    rc = install_admit(&access, unit, INSTALL_MOUNT, 0, 0, 0);
    if (rc) return rc;
    const char target[] = {'h', 'd', (char)('0' + unit), 0};
    if (access.generation && (!prefix || !fstype || !vfs_prefix_same(prefix, "/hd0") ||
        kstrcmp(fstype, "ext2") || kstrcmp(dev_name, target))) {
        install_complete(&access);
        return VFS_ERR_INVAL;
    }
    rc = vfs_register_mount(prefix, dev_name, fstype, access.generation ? &access : 0, usr);
    install_complete(&access);
    return rc;
}

int vfs_install_visible(void *ctx)
{
    const struct install_medium *medium = platform_install_medium();
    if (!platform_install_medium()) return 1;
    for (int i = 0; i < VFS_MAX_FS; i++) {
        MountPoint *mp = &mounts[i];
        u32 unit;
        if (mp->in_use && mp->fs_ctx == ctx && mp->dev_type == VFS_DEV_HD &&
            medium->view_unit(mp->dev_id, &unit))
            return install_mount_visible(unit);
    }
    return 1;
}

void vfs_install_discard(u32 unit)
{
    if (!platform_install_medium()) return;
    const struct install_medium *medium = platform_install_medium();
    for (int i = 0; i < VFS_MAX_FS; i++) {
        MountPoint *mp = &mounts[i];
        u32 raw;
        if (!mp->in_use || mp->dev_type != VFS_DEV_HD ||
            !medium->view_unit(mp->dev_id, &raw) || raw != unit) continue;
        vfs_fd_invalidate_mount(mp->fs_ctx);
        mp->ops->umount(mp->fs_ctx);
        mp->in_use = 0;
        mp->fs_ctx = 0;
        mp->ops = 0;
    }
}

static int vfs_umount_checked_internal(const char *prefix, int management);

int vfs_install_precheck(u32 unit)
{
    if (!platform_install_medium()) return 0;
    const struct install_medium *medium = platform_install_medium();
    u32 raw;
    for (int i = 0; i < VFS_MAX_FS; i++) {
        MountPoint *mp = &mounts[i];
        if (!mp->in_use || mp->dev_type != VFS_DEV_HD ||
            !medium->view_unit(mp->dev_id, &raw) || raw != unit) continue;
        if (vfs_prefix_same(mp->prefix, "/") || vfs_fd_mount_busy(mp->fs_ctx, 0))
            return VFS_ERR_BUSY;
    }
    return 0;
}

int vfs_install_detach(u32 unit)
{
    if (!platform_install_medium()) return 0;
    const struct install_medium *medium = platform_install_medium();
    u32 raw;
    int rc = vfs_install_precheck(unit);
    if (rc) return rc;
    for (int i = 0; i < VFS_MAX_FS; i++) {
        MountPoint *mp = &mounts[i];
        if (!mp->in_use || mp->dev_type != VFS_DEV_HD ||
            !medium->view_unit(mp->dev_id, &raw) || raw != unit) continue;
        int rc = vfs_umount_checked_internal(mp->prefix, 1);
        if (rc) return rc;
    }
    return 0;
}

void vfs_umount(const char *prefix)
{
    int i;
    for (i = 0; i < VFS_MAX_FS; i++) {
        if (mounts[i].in_use && vfs_prefix_same(mounts[i].prefix, prefix)) {
            if (mounts[i].dev_type == VFS_DEV_USB) {
                (void)vfs_umount_checked(prefix);
                return;
            }
            if (platform_install_medium() && !vfs_install_visible(mounts[i].fs_ctx)) return;
            /* そのマウントの FD 全部に失効の印を付けてから fs_ctx を解放する
             * (票 TASK_VFS_FD_PATH)。印を先に見るので、以後の read / write /
             * fstat / seek が解放済みの fs_ctx を触らない。 */
            vfs_fd_invalidate_mount(mounts[i].fs_ctx);
            mounts[i].ops->umount(mounts[i].fs_ctx);
            mounts[i].in_use = 0;
            mounts[i].fs_ctx = (void *)0;
            mounts[i].ops = 0;
            dev_block_ioctl(dev_find(mounts[i].dev_name), DEV_BLOCK_UNMOUNTED, 0);
            break;
        }
    }
}

/* An ext2 image can sit on udN or on another loop without an FS
 * generation hook. Ask the backing device only for loop stale checks. */
int vfs_ctx_backing_stale(void *ctx)
{
    for (int i = 0; i < VFS_MAX_FS; i++) {
        MountPoint *m = &mounts[i];
        if (!m->in_use || m->fs_ctx != ctx) continue;
        if (m->dev_type != VFS_DEV_USB && m->dev_type != VFS_DEV_LOOP) return 0;
        return dev_block_ioctl(dev_find(m->dev_name), DEV_BLOCK_BACKING_STALE, 0) > 0;
    }
    return 0;
}

int vfs_ctx_flush(void *fs_ctx)
{
    for (int i = 0; i < VFS_MAX_FS; i++) {
        if (mounts[i].in_use && mounts[i].fs_ctx == fs_ctx) {
            if (mounts[i].dev_type != VFS_DEV_USB) return 0;
            return dev_block_ioctl(dev_find(mounts[i].dev_name), DEV_BLOCK_FLUSH, 0);
        }
    }
    return 0;
}

static int sync_mount(int i)
{
    int rc = mounts[i].ops->sync ? mounts[i].ops->sync(mounts[i].fs_ctx) : VFS_OK;
    int flush_rc = vfs_ctx_flush(mounts[i].fs_ctx);
    return rc == VFS_OK ? flush_rc : rc;
}

static int vfs_umount_checked_internal(const char *prefix, int management)
{
    int i, rc;

    if (!prefix) return VFS_ERR_INVAL;
    for (i = 0; i < VFS_MAX_FS; i++) {
        if (!mounts[i].in_use || !vfs_prefix_same(mounts[i].prefix, prefix))
            continue;
        if (platform_install_medium() && !management && !vfs_install_visible(mounts[i].fs_ctx))
            return VFS_ERR_BUSY;
        if (vfs_fd_mount_busy(mounts[i].fs_ctx, 1)) return VFS_ERR_BUSY;
        /* ルートを外すと以後のパスが全部行き先を失う (シェル・ライブラリも)。 */
        if (vfs_prefix_same(mounts[i].prefix, "/"))
            return VFS_ERR_BUSY;
        /* 失効した像の FD には再試行しても書き戻せない。 */
        rc = sync_mount(i);
        if (rc < 0) {
            Device *dev = dev_find(mounts[i].dev_name);
            int stale = dev_block_ioctl(dev, DEV_BLOCK_BACKING_STALE, 0);
            if (stale != 1 && stale != 2) return rc;
            console_printf(ATTR_WHITE, stale == 1 ?
                           "umount: %s: backing file lost, discarded unwritten changes\n" :
                           "umount: %s: device removed or medium changed, discarded unwritten changes\n",
                           prefix);
        }
        vfs_fd_invalidate_mount(mounts[i].fs_ctx);
        mounts[i].ops->umount(mounts[i].fs_ctx);
        mounts[i].in_use = 0;
        mounts[i].fs_ctx = (void *)0;
        mounts[i].ops = 0;
        dev_block_ioctl(dev_find(mounts[i].dev_name), DEV_BLOCK_UNMOUNTED, 0);
        return VFS_OK;
    }
    return VFS_ERR_NOTFOUND;
}

int vfs_umount_checked(const char *prefix)
{
    return vfs_umount_checked_internal(prefix, 0);
}

int vfs_dev_mount_count(int drive)
{
    int i, n = 0;
    int type = VFS_DEV_HD;

    if (drive >= OS32_DRV_LOOP(0) && drive < OS32_DRV_LOOP(LOOP_MAX_SLOTS)) {
        type = VFS_DEV_LOOP;
        drive -= OS32_DRV_LOOP(0);
    } else if (drive == OS32_DRV_USB(0) || drive == OS32_DRV_USB(1)) {
        type = VFS_DEV_USB;
        drive -= OS32_DRV_USB(0);
    } else if (drive < 0 || drive >= VFS_DEV_UNIT_MAX) return VFS_ERR_INVAL;
    for (i = 0; i < VFS_MAX_FS; i++) {
        if (mounts[i].in_use && mounts[i].dev_type == type &&
            (type == VFS_DEV_HD ? VFS_HD_UNIT(mounts[i].dev_id) : mounts[i].dev_id) == drive)
            n++;
    }
    return n;
}

int vfs_is_mounted(const char *prefix)
{
    int i;
    for (i = 0; i < VFS_MAX_FS; i++) {
        if (mounts[i].in_use && vfs_prefix_same(mounts[i].prefix, prefix))
            return mounts[i].ops->is_mounted(mounts[i].fs_ctx);
    }
    return 0;
}

/* Match an explicit mount point, or the parsed device used by fsck. */
const char *vfs_fsck_prefix(const char *path, int type, int id, void **ctx)
{
    *ctx = 0;
    for (int i = 0; i < VFS_MAX_FS; i++) {
        MountPoint *m = &mounts[i];
        if (!m->in_use) continue;
        if (path) {
            if (!vfs_prefix_same(m->prefix, path)) continue;
        } else {
            if (m->dev_type != type || m->dev_id != id) continue;
            if (type == VFS_DEV_HD && kstrcmp(m->ops->name, "ext2")) continue;
        }
        *ctx = m->fs_ctx;
        return m->prefix;
    }
    return 0;
}

const char *vfs_fstype(const char *prefix)
{
    int i;
    for (i = 0; i < VFS_MAX_FS; i++) {
        if (mounts[i].in_use && vfs_prefix_same(mounts[i].prefix, prefix)) return mounts[i].ops->name;
    }
    return "";
}

int vfs_fs_info(const char *path, u32 index, OS32_FsInfo *dest, u32 size)
{
    OS32_FsInfo info, *out = &info;
    MountPoint *m = 0;
    if (!dest || size < 288) return VFS_ERR_INVAL;
    if (path) {
        char resolved[VFS_MAX_PATH];
        int rc = vfs_resolve_path(path, resolved, sizeof(resolved));
        if (rc < 0) return rc;
        m = vfs_find_mount(resolved, 0);
        if (!m) return VFS_ERR_NOMOUNT;
    } else {
        for (int i = 0; i < VFS_MAX_FS; i++) {
            /* Lookup also applies the installer's HD visibility rule. */
            if (!mounts[i].in_use || vfs_find_mount(mounts[i].prefix, 0) != &mounts[i])
                continue;
            if (index-- == 0) { m = &mounts[i]; break; }
        }
        if (!m) return VFS_ERR_NOTFOUND;
    }

    VfsOps *ops = m->ops;
    void *ctx = m->fs_ctx;
    kmemset(out, 0, sizeof(*out));
    out->size = size < sizeof(info) ? size : sizeof(info);
    out->part_start = m->part_start;
    out->part_sectors = m->part_sectors;
    kstrncpy(out->dev, m->dev_name, sizeof(out->dev));
    kstrncpy(out->prefix, m->prefix, sizeof(out->prefix));
    if (ops->total_blocks && ops->free_blocks && ops->block_size &&
        ops->is_mounted(ctx) && vfs_resource_prepare(ops, ctx) == 0) {
        out->total_blocks = ops->total_blocks(ctx);
        if (out->total_blocks) {
            out->block_size = ops->block_size(ctx);
            out->free_blocks = ops->free_blocks(ctx);
        }
    }
    kmemcpy(dest, out, out->size);
    return 0;
}

const char *vfs_devname(const char *prefix)
{
    int i;
    for (i = 0; i < VFS_MAX_FS; i++) {
        if (mounts[i].in_use && vfs_prefix_same(mounts[i].prefix, prefix)) return mounts[i].dev_name;
    }
    return "";
}

struct vfs_ls_window_ctx {
    u32 skip, metadata_count;
    vfs_dir_cb cb;
    void *ctx;
};

static void vfs_ls_window_cb(const VfsDirEntry *entry, void *ctx)
{
    struct vfs_ls_window_ctx *w = ctx;
    if (w->skip) { w->skip--; return; }
    if (w->metadata_count) w->metadata_count--;
    w->cb(entry, w->ctx);
}

int vfs_dir_needs_metadata(vfs_dir_cb cb, void *ctx)
{
    if (cb != vfs_ls_window_cb) return 1;
    struct vfs_ls_window_ctx *w = ctx;
    return !w->skip && w->metadata_count;
}

int vfs_ls_window(const char *path, u32 skip, u32 metadata_count,
                  vfs_dir_cb cb, void *ctx, int (*stop)(void))
{
    struct vfs_ls_window_ctx w = { skip, metadata_count, cb, ctx };
    return vfs_ls(path, vfs_ls_window_cb, &w, stop);
}

static int vfs_mount_child(const MountPoint *m, const char *dir, char *out)
{
    int n = vfs_prefix_length(dir);
    int len = vfs_prefix_length(m->prefix);
    if (n == 1) n = 0;
    if (len <= n + 1 || m->prefix[n] != '/' || kstrncmp(dir, m->prefix, n))
        return 0;
    for (int i = n + 1; i < len; i++)
        if (m->prefix[i] == '/') return 0;
    kstrncpy(out, m->prefix + n + 1, len - n);
    return 1;
}

/* 入口の名前と同じ場所に、別の通常の mount があるか (名前はその mount が出す)。 */
static int vfs_entry_covered(const MountPoint *usr, const char *name)
{
    int n = vfs_prefix_length(usr->prefix) - kstrlen(usr_names[0]);
    int len = kstrlen(name);
    for (int i = 0; i < VFS_MAX_FS; i++) {
        const MountPoint *m = &mounts[i];
        if (m->in_use && !m->usr && !kstrncmp(m->prefix, usr->prefix, n) &&
            vfs_prefix_length(m->prefix) == n + len && !kstrncmp(m->prefix + n, name, len)) return 1;
    }
    return 0;
}

int vfs_ls(const char *path, vfs_dir_cb cb, void *ctx, int (*stop)(void))
{
    char resolved[VFS_MAX_PATH], rel_path[VFS_MAX_PATH];
    void *fs_ctx;
    VfsOps *ops;
    int continuing = cb == vfs_ls_window_cb && ((struct vfs_ls_window_ctx *)ctx)->skip;
    int rc = resolve_path(path, resolved, VFS_MAX_PATH, continuing);
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel_path, VFS_MAX_PATH, &fs_ctx);
    if (!ops || !ops->list_dir) return VFS_ERR_NOMOUNT;
    /* A later window continues the same listing. Surface a swap as STALE. */
    if (continuing)
        rc = vfs_resource_prepare(ops, fs_ctx);
    else
        rc = vfs_path_prepare(ops, fs_ctx);
    if (rc != VFS_OK) return rc;
    rc = ops->list_dir(fs_ctx, rel_path, cb, ctx, stop);
    if (rc != VFS_OK) return rc;

    /* 親の実体と重ねず、子の FS (特に /host) には触れない。 */
    for (int i = 0; i < VFS_MAX_FS; i++) {
        static VfsDirEntry entry = { .type = VFS_TYPE_DIR };
        static char child[VFS_MAX_PATH];
        VfsStat st;
        MountPoint *m = &mounts[i];
        if (stop && stop()) return VFS_ERR_IO;
        if (!m->in_use || !vfs_mount_child(m, resolved, entry.name)) continue;
        if (platform_install_medium() && !vfs_install_visible(m->fs_ctx)) continue;
        int n = vfs_prefix_length(rel_path);
        if (n == 1) n = 0;
        for (int j = 0; !j || (m->usr && usr_names[j]); j++) {
            if (j) {
                if (vfs_entry_covered(m, usr_names[j])) continue;
                kstrncpy(entry.name, usr_names[j] + 1, sizeof(entry.name));
            }
            if (n + 1 + kstrlen(entry.name) >= sizeof(child)) continue;
            kmemcpy(child, rel_path, n);
            child[n] = '/';
            kstrncpy(child + n + 1, entry.name, sizeof(child) - n - 1);
            if (ops->stat && ops->stat(fs_ctx, child, &st) == VFS_OK) continue;
            cb(&entry, ctx);
        }
    }
    return VFS_OK;
}

int vfs_read(const char *path, void *buf, u32 max_size)
{
    char resolved[VFS_MAX_PATH], rel_path[VFS_MAX_PATH];
    void *fs_ctx;
    VfsOps *ops;
    int rc = vfs_resolve_path(path, resolved, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel_path, VFS_MAX_PATH, &fs_ctx);
    if (!ops || !ops->read_file) return VFS_ERR_NOMOUNT;
    rc = vfs_path_prepare(ops, fs_ctx);
    if (rc != VFS_OK) return rc;
    return ops->read_file(fs_ctx, rel_path, buf, max_size);
}

int vfs_write(const char *path, const void *data, u32 size)
{
    char resolved[VFS_MAX_PATH], rel_path[VFS_MAX_PATH];
    void *fs_ctx;
    VfsOps *ops;
    int rc = vfs_resolve_path(path, resolved, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel_path, VFS_MAX_PATH, &fs_ctx);
    if (!ops || !ops->write_file) return VFS_ERR_NOMOUNT;
    rc = vfs_resource_prepare(ops, fs_ctx);
    if (rc != VFS_OK) return rc;
    if (vfs_entry(fs_ctx, rel_path)) return VFS_ERR_ISDIR;
    rc = ops->write_file(fs_ctx, rel_path, data, size);
    vfs_ctx_flush(fs_ctx);
    return rc;
}

/* inode を持つ FS で、対象の inode を**操作の前に**取る (票 TASK_VFS_FD_PATH
 * 方針 v3 の 2)。*has = 1 で *ino に番号。NOTFOUND は「無い」(*has = 0、
 * VFS_OK)。それ以外の失敗はそのまま返し、呼び手は**操作をしない** — 取れない
 * まま消すと、その実体を開いている FD に失効の印を付けられない。 */
static int vfs_target_ino(VfsOps *ops, void *fs_ctx, const char *rel,
                          int *has, u32 *ino)
{
    int rc;
    *has = 0;
    *ino = 0;
    if (!ops->ino || !ops->ino->lookup) return VFS_OK;
    rc = ops->ino->lookup(fs_ctx, rel, ino);
    if (rc == VFS_ERR_NOTFOUND) return VFS_OK;
    if (rc != VFS_OK) return rc;
    *has = 1;
    return VFS_OK;
}

static int vfs_rm_impl(const char *path, int follow)
{
    char resolved[VFS_MAX_PATH], rel_path[VFS_MAX_PATH];
    void *fs_ctx;
    VfsOps *ops;
    int rc, has_ino;
    u32 ino;

    if (vfs_last_is_dot(path)) return VFS_ERR_INVAL;
    rc = vfs_resolve_path(path, resolved, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel_path, VFS_MAX_PATH, &fs_ctx);
    if (!ops || !ops->unlink) return VFS_ERR_NOMOUNT;
    rc = vfs_resource_prepare(ops, fs_ctx);
    if (rc != VFS_OK) return rc;
    if (vfs_entry(fs_ctx, rel_path)) return VFS_ERR_ISDIR;

    rc = vfs_target_ino(ops, fs_ctx, rel_path, &has_ino, &ino);
    if (rc != VFS_OK) return rc;
    /* 使用中の loop イメージは消させない (幾何や D88 索引を持つので、
     * 開き直しでは続けられない) */
    if (vfs_fd_pinned_busy(fs_ctx, has_ino, ino, rel_path)) return VFS_ERR_BUSY;

    rc = follow && ops->unlink_target ? ops->unlink_target(fs_ctx, rel_path) :
                                       ops->unlink(fs_ctx, rel_path);
    vfs_ctx_flush(fs_ctx);
    /* **成否を問わず**印を付ける (票 v3 の 2 / Codex A-R2-2)。名前を消した後の
     * 失敗でも旧実体は解放されうる。余分に STALE にするほうへ倒す。 */
    if (has_ino) vfs_fd_invalidate_ino(fs_ctx, ino);
    return rc;
}

int vfs_rm(const char *path)
{
    return vfs_rm_impl(path, 0);
}

int vfs_rm_target(const char *path)
{
    return vfs_rm_impl(path, 1);
}

int vfs_rename(const char *oldpath, const char *newpath)
{
    char old_abs[VFS_MAX_PATH], old_rel[VFS_MAX_PATH];
    char new_abs[VFS_MAX_PATH], new_rel[VFS_MAX_PATH];
    void *old_ctx, *new_ctx;
    VfsOps *old_ops, *new_ops;
    int rc, has_old, has_new;
    u32 old_ino, new_ino;

    /* 利用中による拒否・INVAL・NAMETOOLONG は**印を付ける前**に判定する
     * (ラリー 3 の実装メモ)。印は FS の操作に入った場合だけ。 */
    if (vfs_last_is_dot(oldpath) || vfs_last_is_dot(newpath)) return VFS_ERR_INVAL;
    rc = vfs_resolve_path(oldpath, old_abs, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;
    rc = vfs_resolve_path(newpath, new_abs, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;

    old_ops = vfs_route(old_abs, old_rel, VFS_MAX_PATH, &old_ctx);
    new_ops = vfs_route(new_abs, new_rel, VFS_MAX_PATH, &new_ctx);

    if (!old_ops || !new_ops) return VFS_ERR_NOMOUNT;
    rc = vfs_resource_prepare(old_ops, old_ctx);
    if (rc != VFS_OK) return rc;
    if (old_ctx != new_ctx) {
        rc = vfs_resource_prepare(new_ops, new_ctx);
        if (rc != VFS_OK) return rc;
    }

    /* 異なるファイルシステム間の移動は許容しない */
    if (old_ops != new_ops || old_ctx != new_ctx) return VFS_ERR_INVAL;

    if (!old_ops->rename) return VFS_ERR_INVAL;
    /* マウント点そのものは付け替えられないし、付け替え先にもならない */
    if (vfs_entry(old_ctx, old_rel) || vfs_entry(new_ctx, new_rel)) return VFS_ERR_INVAL;

    /* ユーザー決裁 ① (ラリー 3、A-R3-1): 開いている SQLite DB とその
     * ジャーナル、およびそれらの祖先ディレクトリは付け替えさせない。SQLite は
     * ジャーナルを**開いた時の名前**で作り・消すので、付け替えるとジャーナルが
     * 別の場所に残る / 見つからない (hot journal を取り逃がす)。 */
    if (vfs_fd_rename_busy(old_ctx, old_rel, new_rel)) return VFS_ERR_BUSY;

    /* 置き換えられる宛先の inode を操作の前に取る。宛先の NOTFOUND は正常。
     * 元の inode も取る — rename(f,f) や同じ inode のハードリンク間では宛先の
     * 実体は解放されないので印を付けない。 */
    rc = vfs_target_ino(old_ops, old_ctx, old_rel, &has_old, &old_ino);
    if (rc != VFS_OK) return rc;
    rc = vfs_target_ino(old_ops, old_ctx, new_rel, &has_new, &new_ino);
    if (rc != VFS_OK) return rc;
    if (has_new && has_old && old_ino == new_ino) has_new = 0;
    /* 使用中の loop イメージを置き換えさせない。inode を持たない FS の FD は
     * パスで動くので、元の名前 (と祖先) が動くのも断る */
    if (vfs_fd_pinned_busy(old_ctx, has_new, new_ino, new_rel)) return VFS_ERR_BUSY;
    if (!old_ops->ino && vfs_fd_pinned_busy(old_ctx, 0, 0, old_rel))
        return VFS_ERR_BUSY;

    rc = old_ops->rename(old_ctx, old_rel, new_rel);
    vfs_ctx_flush(old_ctx);
    /* 成否を問わず、置き換えられうる宛先の FD に印を付ける (公開後の失敗でも
     * 旧宛先は解放されうる、Codex A-R2-2) */
    if (has_new && has_old) vfs_fd_invalidate_ino(old_ctx, new_ino);
    return rc;
}

int vfs_mkdir(const char *path)
{
    char resolved[VFS_MAX_PATH], rel_path[VFS_MAX_PATH];
    void *fs_ctx;
    VfsOps *ops;
    int rc;
    if (vfs_last_is_dot(path)) return VFS_ERR_INVAL;
    rc = vfs_resolve_path(path, resolved, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel_path, VFS_MAX_PATH, &fs_ctx);
    if (!ops || !ops->mkdir) return VFS_ERR_NOMOUNT;
    rc = vfs_resource_prepare(ops, fs_ctx);
    if (rc != VFS_OK) return rc;
    /* マウント点 (= FS のルート) は必ず在る。POSIX の mkdir("/") と同じ EXIST。
     * 以前は FS へ "/" のまま渡り、ext2 が名前の無いディレクトリを作っていた
     * (票 TASK_EXT2_EMPTY_NAME: pkg 展開の ensure_parent_dirs が呼ぶ
     * mkdir("/hd0") が cdinst の NHD のルートに inode 23 を作った)。
     * mkdir -p 型の呼び手 (pkg.c / tar.c) は EXIST を「在る」と読む。 */
    if (vfs_entry(fs_ctx, rel_path)) return VFS_ERR_EXIST;   /* mkdir */
    rc = ops->mkdir(fs_ctx, rel_path);
    vfs_ctx_flush(fs_ctx);
    return rc;
}

int vfs_rmdir(const char *path)
{
    char resolved[VFS_MAX_PATH], rel_path[VFS_MAX_PATH];
    void *fs_ctx;
    VfsOps *ops;
    int rc;
    /* `rmdir a/.` を正規化すると a 自体を消す。正規化の前に断る */
    if (vfs_last_is_dot(path)) return VFS_ERR_INVAL;
    rc = vfs_resolve_path(path, resolved, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel_path, VFS_MAX_PATH, &fs_ctx);
    if (!ops || !ops->rmdir) return VFS_ERR_NOMOUNT;
    rc = vfs_resource_prepare(ops, fs_ctx);
    if (rc != VFS_OK) return rc;
    if (vfs_entry(fs_ctx, rel_path)) return VFS_ERR_INVAL;   /* マウント中のルート */
    /* inode を持たない FS (FAT / HostDrv) の pinned FD はパスで動く。FS の
     * rmdir がファイルを消す実装 (FatFs の f_unlink) だと使用中の実体を
     * 失うので、名前か祖先が pinned の FD に当たれば断る (二重の防御、
     * FAT 側は種別を見て NOTDIR — 実装レビュー ラリー 3)。 */
    if (!ops->ino && vfs_fd_pinned_busy(fs_ctx, 0, 0, rel_path))
        return VFS_ERR_BUSY;
    /* ディレクトリは open できないので失効させる FD は無い */
    rc = ops->rmdir(fs_ctx, rel_path);
    vfs_ctx_flush(fs_ctx);
    return rc;
}

int vfs_sync(void)
{
    int i, rc = VFS_OK, cur_rc;
    for (i = 0; i < VFS_MAX_FS; i++) {
        if (mounts[i].in_use) {
            cur_rc = sync_mount(i);
            if (cur_rc != VFS_OK) rc = cur_rc;
        }
    }
    return rc;
}

/* stat の st_dev をマウント単位で決める。FS ドライバは st_dev を埋めない
 * (ext2/iso9660 は 0 固定、hostdrv/fatfs は kmemset のまま) ので、VFS が
 * 正典として上書きする。値は VFS_MOUNT_DEV_ENCODE() + 1 — +1 は「不明」を
 * 表す 0 と衝突させないため。vfs_mount() が断る二重マウントの鍵は
 * (FS, 種別, dev_id) で、この値は (種別, dev_id) だけから作るので、**同じ dev_id を
 * 別の FS ドライバで**マウントした 2 つ (例: 同じ hd の ext2 と FAT) は同じ
 * st_dev になる。一意なのは「同じ FS ドライバのマウント同士」の間。filer の
 * 同一判定は st_ino != 0 のときだけ st_dev/st_ino を見るので、st_ino を
 * 埋めない FAT/hostdrv とは衝突しない (独立レビュー 2026-09-10 の訂正)。 */
static u32 vfs_mount_dev_of(const MountPoint *mnt)
{
    return (u32)VFS_MOUNT_DEV_ENCODE(mnt->dev_type, mnt->dev_id) + 1U;
}

static u32 vfs_dev_of_resolved(const char *resolved)
{
    MountPoint *mnt = vfs_find_mount(resolved, (const char **)0);
    return mnt ? vfs_mount_dev_of(mnt) : 0U;
}

u32 vfs_path_dev(const char *path)
{
    char resolved[VFS_MAX_PATH];

    if (!path) return 0U;
    if (vfs_resolve_path(path, resolved, VFS_MAX_PATH) != VFS_OK) return 0U;
    return vfs_dev_of_resolved(resolved);
}

/* Compare the names in their owning filesystem, before any destructive open. */
int vfs_same_file(const char *first, const char *second)
{
    char a[VFS_MAX_PATH], b[VFS_MAX_PATH];
    char ra[VFS_MAX_PATH], rb[VFS_MAX_PATH];
    void *ca, *cb;
    VfsStat sa, sb;
    int rc = vfs_resolve_path(first, a, sizeof(a));
    if (rc != VFS_OK) return rc;
    rc = vfs_resolve_path(second, b, sizeof(b));
    if (rc != VFS_OK) return rc;
    if (!kstrcmp(a, b)) return 1;

    VfsOps *ops = vfs_route(a, ra, sizeof(ra), &ca);
    VfsOps *other = vfs_route(b, rb, sizeof(rb), &cb);
    if (!ops || !other) return VFS_ERR_NOMOUNT;
    if (ops != other || vfs_dev_of_resolved(a) != vfs_dev_of_resolved(b)) return 0;
    if (ops->stat) {
        rc = vfs_stat_wide(a, &sa);
        if (rc == VFS_ERR_NOTFOUND) return 0;
        if (rc != VFS_OK) return rc;
        rc = vfs_stat_wide(b, &sb);
        if (rc == VFS_ERR_NOTFOUND) return 0;
        if (rc != VFS_OK) return rc;
        if (sa.st_ino && sb.st_ino)
            return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
    }
    if (ops->same_file)
        return ops->same_file(ca, ra, rb);
    for (int i = 0; ; ++i) {
        u8 left = ra[i], right = rb[i];
        if (ops->name_fold) {
            left = ops->name_fold(left);
            right = ops->name_fold(right);
        }
        if (left != right) return 0;
        if (!left) return 1;
    }
}

/* マウントルート ("/") の stat 合成。FatFs の f_stat はルートに
 * FR_INVALID_NAME を返すなど、FS ドライバはルートを stat できないことがある */
static void vfs_synth_root_stat(VfsStat *buf)
{
    kmemset(buf, 0, sizeof(VfsStat));
    buf->st_mode  = OS_S_IFDIR | OS_S_IRWXU;
    buf->st_nlink = 2;
}

int vfs_stat_wide(const char *path, VfsStat *buf)
{
    char resolved[VFS_MAX_PATH], rel_path[VFS_MAX_PATH];
    void *fs_ctx;
    VfsOps *ops;
    u32 dev;
    int rc;

    if (!buf) return VFS_ERR_INVAL;

    rc = vfs_resolve_path(path, resolved, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel_path, VFS_MAX_PATH, &fs_ctx);

    if (!ops) return VFS_ERR_NOMOUNT;
    rc = vfs_path_prepare(ops, fs_ctx);
    if (rc != VFS_OK) return rc;
    dev = vfs_dev_of_resolved(resolved);
    if (!ops->stat) {
        if (vfs_rel_is_root(rel_path)) {
            vfs_synth_root_stat(buf);
            buf->st_dev = dev;
            return VFS_OK;
        }
        return VFS_ERR_NOMOUNT;
    }
    rc = ops->stat(fs_ctx, rel_path, buf);
    if (rc == VFS_ERR_STALE || rc == OS32_ERR_HOSTDOWN) return rc;
    if (rc != VFS_OK && vfs_rel_is_root(rel_path)) {
        vfs_synth_root_stat(buf);
        buf->st_dev = dev;
        return VFS_OK;
    }
    /* FS が入れた st_dev (どれも 0) は VFS が上書きする。別デバイスで
     * inode 番号が一致しても (st_dev, st_ino) が衝突しないようにするため */
    if (rc == VFS_OK) {
        buf->st_dev = dev;
        vfs_stat_blocks(ops, fs_ctx, buf);
    }
    return rc;
}

/* ======================================================================== */
/*  vfs_set_mtime — 更新日時の設定 (票 H3 / 設計書 §5.2)                     */
/*                                                                          */
/*  VfsOps の set_mtime は**任意実装**。持たない FS は VFS_ERR_NOSYS を返す  */
/*  — これは失敗ではなく「この FS には無い」という答えで、呼び手 (hsync) は  */
/*  内容の同期を続けたまま「時刻の保存を省略した」と表示する。              */
/*                                                                          */
/*  mtime == 0 は現行 ABI で「不明」の印 (VfsStat に有効性ビットが無い)。  */
/*  不明を書き込めてしまうと、次の同期で「証拠が無い」状態を自分で作る       */
/*  ことになるので、ここで断る。                                            */
/* ======================================================================== */
int vfs_set_mtime(const char *path, os_time_t mtime)
{
    char resolved[VFS_MAX_PATH], rel_path[VFS_MAX_PATH];
    void *fs_ctx;
    VfsOps *ops;
    int rc;

    if (!path || !path[0]) return VFS_ERR_INVAL;
    if (mtime == 0) return VFS_ERR_INVAL;      /* 0 = 不明。書かせない */

    rc = vfs_resolve_path(path, resolved, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel_path, VFS_MAX_PATH, &fs_ctx);
    if (!ops) return VFS_ERR_NOMOUNT;
    rc = vfs_resource_prepare(ops, fs_ctx);
    if (rc != VFS_OK) return rc;
    if (!ops->set_mtime) return VFS_ERR_NOSYS;
    rc = ops->set_mtime(fs_ctx, rel_path, mtime);
    vfs_ctx_flush(fs_ctx);
    return rc;
}

/* vfs_path_kind の list_dir プローブ用 (何もしない) */
static void vfs_kind_probe_cb(const VfsDirEntry *entry, void *ctx)
{
    (void)entry; (void)ctx;
}

int vfs_path_kind(const char *path)
{
    char resolved[VFS_MAX_PATH], rel_path[VFS_MAX_PATH];
    void *fs_ctx;
    VfsOps *ops;
    VfsStat st;
    int rc;

    rc = vfs_resolve_path(path, resolved, VFS_MAX_PATH);
    if (rc != VFS_OK) return rc;
    ops = vfs_route(resolved, rel_path, VFS_MAX_PATH, &fs_ctx);
    if (!ops) return VFS_ERR_NOMOUNT;
    rc = vfs_resource_prepare(ops, fs_ctx);
    if (rc != VFS_OK) return rc;

    /* マウントルートは常にディレクトリ (FS ドライバに聞かない) */
    if (vfs_rel_is_root(rel_path)) return VFS_KIND_DIR;

    /* stat を**持っている**ドライバの答えは最終判断。失敗してもプローブへ
     * 落とさない (Codex 実装レビュー 往復 3 の B6)。
     * 以前は NOTFOUND 以外の失敗を「stat 未対応」とみなして下へ落としていた
     * ので、stat が一時的に読めなかっただけのディレクトリが
     * get_file_size (ディレクトリでも成功する) でファイルに化け、
     * `cd` が NOTDIR になり `sys_open` のディレクトリ拒否をすり抜けた。
     * 「未対応」はドライバが stat を**持たない**ことで表す。 */
    if (ops->stat) {
        rc = ops->stat(fs_ctx, rel_path, &st);
        if (rc == VFS_OK) {
            return ((st.st_mode & OS_S_IFMT) == OS_S_IFDIR) ? VFS_KIND_DIR : VFS_KIND_FILE;
        }
        return rc;
    }

    /* stat を持たない FS だけのプローブ: list_dir が通ればディレクトリ、
     * get_file_size が通ればファイル。
     * **「読めなかった」エラーはそのまま伝える** — get_file_size は
     * ディレクトリでも成功するので、ここで落とすとファイルに化ける。
     * 次へ進むのは「ディレクトリではない」と分かったときだけ。 */
    if (ops->list_dir) {
        rc = ops->list_dir(fs_ctx, rel_path, vfs_kind_probe_cb, (void *)0, 0);
        if (rc == VFS_OK) return VFS_KIND_DIR;
        if (rc != VFS_ERR_NOTDIR && rc != VFS_ERR_NOTFOUND) return rc;
    }
    if (ops->get_file_size) {
        u64 sz;
        rc = ops->get_file_size(fs_ctx, rel_path, &sz);
        if (rc == VFS_OK) return VFS_KIND_FILE;
        /* サイズ取得がディレクトリを断ったなら、それは種別が**分かった**と
         * いうこと (票 B8 の ③ で ext2 / HostDrv の両方が断るようにした)。 */
        if (rc == VFS_ERR_ISDIR) return VFS_KIND_DIR;
        /* 「読めなかった」を「無い」と読み替えない (票 B8) */
        if (rc != VFS_ERR_NOTFOUND) return rc;
    }
    return VFS_ERR_NOTFOUND;
}


/* A remount at the same prefix/device/context is a different lifetime. */
u32 vfs_path_mount_generation(const char *path)
{
    char resolved[VFS_MAX_PATH];
    MountPoint *mnt;
    if (vfs_resolve_path(path, resolved, sizeof(resolved)) != VFS_OK) return 0;
    mnt = vfs_find_mount(resolved, (const char **)0);
    return mnt ? mnt->generation : 0;
}

void vfs_stat_blocks(VfsOps *ops, void *ctx, VfsStat *st)
{
    /* ext2 は inode の実割当を返す。 */
    if (ops->ino && ops->ino->size) return;
    u32 unit = ops->block_size ? ops->block_size(ctx) : 0;
    if (!unit) unit = 512;
    st->st_blocks = (st->st_size / unit + !!(st->st_size % unit)) * unit / 512;
}

int vfs_stat_narrow(const VfsStat *st, OS32_Stat *buf)
{
    if (!buf) return VFS_ERR_INVAL;
    if (st->st_size > U32_MAX) return OS32_ERR_OVERFLOW;
    *buf = (OS32_Stat){st->st_dev, st->st_ino, st->st_mode, st->st_nlink,
        st->st_uid, st->st_gid, (u32)st->st_size, st->st_atime, st->st_mtime, st->st_ctime};
    return VFS_OK;
}

int vfs_stat_copy64(const VfsStat *st, OS32_Stat64 *buf, u32 size)
{
    OS32_Stat64 result = {
        size < sizeof(result) ? size : sizeof(result), st->st_dev, st->st_ino,
        st->st_mode, st->st_nlink, st->st_uid, st->st_gid,
        (u32)st->st_size, (u32)(st->st_size >> 32), (u32)st->st_blocks,
        st->st_atime, st->st_mtime, st->st_ctime
    };
    if (!buf || size < sizeof(result.size)) return VFS_ERR_INVAL;
    kmemcpy(buf, &result, result.size);
    return VFS_OK;
}

int vfs_stat(const char *path, OS32_Stat *buf)
{
    VfsStat st;
    int rc = vfs_stat_wide(path, &st);
    return rc ? rc : vfs_stat_narrow(&st, buf);
}

int vfs_stat64(const char *path, OS32_Stat64 *buf, u32 size)
{
    VfsStat st;
    int rc = vfs_stat_wide(path, &st);
    return rc ? rc : vfs_stat_copy64(&st, buf, size);
}
