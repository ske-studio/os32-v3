#include "../lib/rt/decimal64.h"
#include "ls.h"
#include "cmd_output.h"
#include "cmd_fs_shared.h"
#include <stdio.h>
#include "msg/os32_msg.h"
#include "msg_sh.h"

static void sh_text(void *ctx, const char *p, unsigned len)
{
    if (!ctx) {
        g_api->sys_write(2, p, len);
        return;
    }
    char buf[65];
    while (len) {
        unsigned n = len > 64 ? 64 : len;
        while (n < len && n && (p[n] & 0xc0) == 0x80) n--;
        if (!n) return;
        for (unsigned i = 0; i < n; i++) buf[i] = p[i];
        buf[n] = 0;
        g_api->kprintf(*(u8 *)ctx, "%s", buf);
        p += n;
        len -= n;
    }
}

static void sh_arg(void *ctx, const char *spec, char conv, OS32_MsgArg a)
{
    if (!ctx) {
        char buf[24];
        const char *text = a.s;
        if (conv != 's') {
            snprintf(buf, sizeof(buf), spec, a.i);
            text = buf;
        }
        g_api->sys_write(2, text, strlen(text));
        return;
    }
    if (conv == 's') g_api->kprintf(*(u8 *)ctx, spec, a.s);
    else g_api->kprintf(*(u8 *)ctx, spec, a.i);
}

void sh_msg(u8 attr, unsigned long id, const char *en, ...)
{
    static const OS32_MsgSink sink = { sh_text, sh_arg };
    OS32_MsgArg args[9];
    va_list ap;
    va_start(ap, en);
    int n = os32_msg_collect(en, ap, args);
    va_end(ap);
    int redirected = attr == ATTR_RED && !g_api->sys_isatty(2);
    if (redirected) fflush(stdout);
    os32_msg_walk(os32_msg(id, en), args, n, &sink, redirected ? NULL : &attr);
}

static void *sh_alloc(unsigned long bytes)
{
    return g_api->mem_alloc(bytes);
}

/* 常駐シェルの固定枠 256 KiB の半分までを先に取る。 */
#define IO_BUF_SIZE (128 * 1024)
#define IO_BUF_SMALL (64 * 1024)
static u32 io_capacity;
static u8 *io_buf = NULL;

static int ensure_io_buf(u32 capacity)
{
    if (io_buf) return 0;
    io_capacity = capacity;
    io_buf = (u8 *)g_api->mem_alloc(io_capacity);
    if (!io_buf && capacity > IO_BUF_SMALL) {
        io_capacity = IO_BUF_SMALL;
        io_buf = (u8 *)g_api->mem_alloc(io_capacity);
    }
    return io_buf ? 0 : -1;
}

static void release_io_buf(void)
{
    if (io_buf) { g_api->mem_free(io_buf); io_buf = NULL; }
}

static int refuse_same_file(const char *cmd, const char *src, const char *dst)
{
    int rc = g_api->sys_same_file(src, dst);
    if (rc < 0)
        sh_msg(ATTR_RED, M_COMPARE,
                       cmd, src, dst, fs_strerror(rc));
    else if (rc)
        sh_msg(ATTR_RED, M_SAME_FILE, cmd, src, dst);
    return rc != 0;
}

static unsigned long long stat_size(const OS32_Stat64 *st)
{
    return (unsigned long long)st->st_size_hi << 32 | st->st_size_lo;
}

enum { RP_DIRECT, RP_TMP, RP_REFUSE };

static int replace_plan(const OS32_Stat64 *dst, const char *dst_path, unsigned long long new_size)
{
    OS32_FsInfo fs;
    if (g_api->sys_fs_info(dst_path, 0, &fs, sizeof(fs)) == 0 && fs.total_blocks) {
        /* Block sizes are powers of two. FAT has no inode number.
         * ramfs (rd) has inodes but no indirect blocks. */
        unsigned shift = __builtin_ctz(fs.block_size);
        unsigned long long cost = (new_size + fs.block_size - 1) >> shift;
        /* ext2 の先頭 12 ブロックは inode から直接参照する。 */
        if (cost > 12 && dst->st_ino && !(fs.dev[0] == 'r' && fs.dev[1] == 'd')) {
            unsigned a = shift - 2;
            cost += (cost >> a) + (cost >> (2 * a)) + 3;
        }
        if (cost > fs.free_blocks) {
            u32 old = dst->st_blocks >> (shift - 9);
            return cost - fs.free_blocks <= old ? RP_DIRECT : RP_REFUSE;
        }
    }
    return dst->st_nlink >= 2 ? RP_DIRECT : RP_TMP;
}

static int replace_tmp_open(char *tmp, u32 cap, const char *dst_path)
{
    u32 dir = 0;
    for (u32 i = 0; dst_path[i]; ++i)
        if (dst_path[i] == '/') dir = i + 1;
    if (dir + sizeof("~R000000.TMP") > cap) return -1;
    memcpy(tmp, dst_path, dir);
    memcpy(tmp + dir, "~R000000.TMP", sizeof("~R000000.TMP"));
    u32 tick = g_api->get_tick();
    for (u32 i = 0; i < 4; ++i) {
        u32 n = (tick + i) & 0xffffff;
        for (int j = 7; j >= 2; --j, n >>= 4)
            tmp[dir + j] = "0123456789ABCDEF"[n & 15];
        OS32_Stat64 st;
        int rc = g_api->sys_stat64(tmp, &st, sizeof(st));
        if (rc == OS32_ERR_NOTFOUND)
            return g_api->sys_open(tmp, KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_LARGEFILE);
        if (rc) return -1;
    }
    return -1;
}

static void replace_discard(const char *cmd, const char *tmp)
{
    int rc = g_api->sys_unlink(tmp);
    if (rc && rc != OS32_ERR_NOTFOUND)
        sh_msg(ATTR_RED, M_CANNOT_REMOVE, cmd, tmp, fs_strerror(rc));
}

/* os32-userland/userland/rust/filer/src/model.rs と共通の借用条件。 */
#define COPY_LOAN (1024u * 1024u)
#define COPY_FREE_PAGES (5u * COPY_LOAN / 4096u)

static u8 *copy_loan(const char *dst, unsigned long long size, u32 capacity)
{
    OS32_FsInfo fs;
    MemStat mem;
    if (size <= capacity || g_api->sys_fs_info(dst, 0, &fs, sizeof(fs)) ||
        fs.dev[0] != 'h' || fs.dev[1] != 'd' ||
        g_api->mem_stat(0, &mem, sizeof(mem)) < 0 ||
        mem.phys_free_pages < COPY_FREE_PAGES) return NULL;
    return g_api->mem_alloc(COPY_LOAN);
}

static int copy_body(const char *cmd_name, int fd_in, const char *src, int fd_out,
                     const char *dst, u8 *buf, u32 capacity, u32 limit,
                     unsigned long long expected, unsigned long long *copied)
{
    u32 used = 0;
    int result = -1;
    int shown = 0;
    int progress = expected >= (16u << 20) && g_api->sys_isatty(1);
    /* R6: read / write の失敗をここで拾って**負**を返す。0 を返していたころ、
     * 別 FS への mv (do_move_file) が「コピーできた」と読んで sys_unlink(src)
     * まで走り、中途半端な複製だけを残して原本を消していた。 */
    while (1) {
        if (sh_terminal_input) sh_yield_gui();
        if (exec_cmd_interrupted()) break;
        u32 room = limit - used;
        int sz = g_api->sys_read(fd_in, buf + used, room < capacity ? room : capacity);
        if (sz < 0) {
            if (shown) g_api->kprintf(ATTR_WHITE, "\n");
            sh_msg(ATTR_RED, M_READ_FAILED, cmd_name, src);
            return -1;
        }
        used += (u32)sz;
        if (sz && limit > capacity && used < limit) continue;
        for (u32 pos = 0; pos < used; ) {
            if (pos && sh_terminal_input) sh_yield_gui();
            if (pos && exec_cmd_interrupted()) goto done;
            u32 part = used - pos;
            if (sh_terminal_input && part > capacity) part = capacity;
            int n = g_api->sys_write(fd_out, buf + pos, part);
            if (n <= 0) {
                if (shown) g_api->kprintf(ATTR_WHITE, "\n");
                sh_msg(ATTR_RED, M_WRITE_FAILED,
                               cmd_name, dst, fs_strerror(n ? n : OS32_ERR_IO));
                return -1;
            }
            pos += n;
        }
        *copied += used;
        if (progress && (*copied >> 23) != ((*copied - used) >> 23)) {
            shown = 1;
            g_api->kprintf(ATTR_WHITE, "\r  %s: %u / %u MiB", cmd_name,
                           (u32)(*copied >> 20), (u32)(expected >> 20));
        }
        if (!sz) {
            result = 0;
            break;
        }
        used = 0;
    }
done:
    if (shown) g_api->kprintf(ATTR_WHITE, "\n");
    return result;
}

int shell_copy_stream(const char *cmd_name, const char *src, const char *dst,
                      u8 *buf, u32 capacity, unsigned long long *total)
{
    int fd_in, fd_out = -1, rc;

    unsigned long long copied = 0;
    if (refuse_same_file(cmd_name, src, dst)) return -1;
    fd_in = g_api->sys_open(src, KAPI_O_RDONLY | KAPI_O_LARGEFILE);
    if (fd_in < 0) {
        sh_msg(ATTR_RED, M_CANNOT_OPEN,
                       cmd_name, src, fs_strerror(fd_in));
        return -1;
    }

    if (exec_cmd_interrupted()) {
        g_api->sys_close(fd_in);
        return -1;
    }
    OS32_Stat64 original, copy;
    rc = g_api->sys_stat64(dst, &copy, sizeof(copy));
    int new_dst = rc == OS32_ERR_NOTFOUND;
    if ((rc && !new_dst) || exec_cmd_interrupted()) {
        if (rc && !new_dst)
            sh_msg(ATTR_RED, M_CANNOT_STAT, cmd_name, dst, fs_strerror(rc));
        g_api->sys_close(fd_in);
        return -1;
    }
    rc = g_api->sys_stat64(src, &original, sizeof(original));
    if (rc || exec_cmd_interrupted()) {
        g_api->sys_close(fd_in);
        if (rc) sh_msg(ATTR_RED, M_VERIFY_FAILED, cmd_name, src);
        return -1;
    }

    unsigned long long expected = stat_size(&original);
    char tmp[PATH_MAX_LEN];
    int plan = RP_DIRECT;
    if (!new_dst && (copy.st_mode & OS_S_IFMT) == OS_S_IFREG) {
        plan = replace_plan(&copy, dst, expected);
    }
    u8 *loan = copy_loan(dst, expected, capacity);
    if (plan == RP_TMP) fd_out = replace_tmp_open(tmp, sizeof(tmp), dst);
    int temporary = fd_out >= 0;
    int flags = KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_LARGEFILE;
    if (!temporary)
        fd_out = g_api->sys_open(dst, flags);
    if (fd_out >= 0) {
        OS32_Off64 end = {original.st_size_lo, original.st_size_hi}, zero = {0}, pos;
        /* 新規も作成後なら inode の有無で FAT と ext2 を区別できる。 */
        if (new_dst && (original.st_mode & OS_S_IFMT) == OS_S_IFREG &&
            !g_api->sys_stat64(dst, &copy, sizeof(copy))) {
            copy.st_blocks = 0;
            if (replace_plan(&copy, dst, expected) == RP_REFUSE) plan = RP_REFUSE;
        }
        rc = g_api->sys_lseek64(fd_out, &end, 0, &pos);
        if (!rc) rc = g_api->sys_lseek64(fd_out, &zero, 0, &pos);
        if (rc || plan == RP_REFUSE || exec_cmd_interrupted()) {
            g_api->sys_close(fd_out);
            g_api->sys_close(fd_in);
            if (rc == OS32_ERR_OVERFLOW)
                sh_msg(ATTR_RED, M_COPY_LIMIT, cmd_name, src, dst);
            else if (rc || plan == RP_REFUSE)
                sh_msg(ATTR_RED, M_WRITE_FAILED, cmd_name, dst,
                       fs_strerror(rc ? rc : OS32_ERR_NOSPC));
            goto discard;
        }
        if (!temporary && !new_dst) {
            g_api->sys_close(fd_out);
            fd_out = g_api->sys_open(dst, flags | KAPI_O_TRUNC);
        }
    }
    if (fd_out < 0) {
        sh_msg(ATTR_RED, M_CANNOT_CREATE,
                       cmd_name, dst, fs_strerror(fd_out));
        g_api->sys_close(fd_in);
        goto discard;
    }

    const char *out_path = temporary ? tmp : dst;
    rc = copy_body(cmd_name, fd_in, src, fd_out, dst, loan ? loan : buf,
                   capacity, loan ? COPY_LOAN : capacity, expected, &copied);
    g_api->sys_close(fd_in);
    g_api->sys_close(fd_out);
    if (rc || exec_cmd_interrupted()) goto discard;
    int verified = g_api->sys_stat64(out_path, &copy, sizeof(copy)) == 0 &&
                   expected == copied && stat_size(&copy) == copied;
    if (exec_cmd_interrupted() || !verified) {
        if (!verified) sh_msg(ATTR_RED, M_VERIFY_FAILED, cmd_name, src);
        goto discard;
    }
    if (temporary && (rc = g_api->sys_rename(tmp, dst)) != 0) {
        sh_msg(ATTR_RED, M_CANNOT_CREATE, cmd_name, dst, fs_strerror(rc));
        goto discard;
    }
    if (loan) g_api->mem_free(loan);
    if (total) *total = copied;
    return 0;

discard:
    if ((temporary || new_dst) && exec_cmd_interrupted())
        sh_msg(ATTR_RED, M_COPY_STOP, cmd_name, temporary ? tmp : dst);
    if (loan) g_api->mem_free(loan);
    if (temporary) replace_discard(cmd_name, tmp);
    if (new_dst) {
        rc = g_api->sys_unlink_target(dst);
        /* 読み取り専用なら作られていない。理由は作成の失敗で出した。 */
        if (rc && rc != OS32_ERR_NOTFOUND && rc != OS32_ERR_ROFS)
            sh_msg(ATTR_RED, M_CANNOT_REMOVE, cmd_name, dst, fs_strerror(rc));
    }
    return -1;
}

static int do_copy_file(const char *cmd_name, const char *src, const char *dst, unsigned long long *total)
{
    if (ensure_io_buf(IO_BUF_SIZE) < 0) {
        sh_msg(ATTR_RED, M_NO_MEMORY, cmd_name);
        return -1;
    }
    return shell_copy_stream(cmd_name, src, dst, io_buf, io_capacity, total);
}

/* 種別を問う。**分からなければ断る** (TASK_FS_TYPE §3、docs/design/fs/ext2/ext2_super.md#落とし穴)。
 *
 * fs_is_dir() は stat と列挙の両方が失敗すると 0 を返すので、それを「ファイル」
 * と読むと cp -r が宛先直下へ展開して既存ファイルを上書きし、rm が読めない
 * ディレクトリを unlink へ渡していた。ここでは「読めなかった」を「ファイル」
 * にも「無い」にも読み替えない。
 *
 * 戻り値: FS_KIND_DIR / FS_KIND_FILE / OS32_ERR_NOTFOUND (無いと分かった)。
 *         それ以外の負値は判定できなかったことを表し、断りを表示済み。 */
static int file_kind_or_refuse(const char *cmd_name, const char *path)
{
    int kind = fs_path_kind(path);

    if (kind >= 0 || kind == OS32_ERR_NOTFOUND) return kind;
    sh_msg(ATTR_RED, M_FILE_TYPE,
                   cmd_name, path, fs_strerror(kind));
    return kind;
}

#define FILE_KIND_UNKNOWN(k) ((k) < 0 && (k) != OS32_ERR_NOTFOUND)

/* 再帰コピー: エントリ収集方式 */
#define MAX_COPY_DEPTH   8

/* 1 段の一覧。名前を詰めて並べる: 種類 1 バイト ('d' か 'f') + 名前 + NUL。
 * 先に大きさを数えて要る分だけ取るので、件数の上限は無い。再帰の段ごとに
 * 1 つ持つ (スタックには置かない)。 */
struct copy_list {
    char *data;     /* NULL の間は数えるだけ */
    u32 size, used;
};

static void collect_entries_cb(const DirEntry_Ext *entry, void *ctx)
{
    struct copy_list *list = ctx;
    u32 need;

    /* . と .. をスキップ */
    if (entry->name[0] == '.' &&
        (entry->name[1] == '\0' || (entry->name[1] == '.' && entry->name[2] == '\0')))
        return;

    need = strlen(entry->name) + 2;
    if (list->data) {
        if (need > list->size - list->used) return;
        list->data[list->used] = entry->type == OS32_FILE_TYPE_DIR ? 'd' : 'f';
        memcpy(list->data + list->used + 1, entry->name, need - 1);
    }
    list->used += need;
}

/* ディレクトリの再帰コピー (collect-then-copy)。
 * 戻り値: 0 = 全部通った / 非 0 = 1 件でも失敗した (票 §2-3「赤字 = 非 0」)。*/
static int do_copy_recursive_impl(const char *src, const char *dst, int depth)
{
    struct copy_list list = {0};
    u32 at;
    int rc;
    int status = 0;

    if (depth >= MAX_COPY_DEPTH) {
        sh_msg(ATTR_RED, M_CP_DEPTH, src);
        return SH_STATUS_ERROR;
    }

    /* **収集が先、mkdir は後**。列挙の失敗で引き返す経路が mkdir の後ろに
     * あったので、宛先に**空のディレクトリだけ**が残っていた。 */
    rc = os32_ls(src, collect_entries_cb, &list);
    if (rc >= 0) {
        list.size = list.used;
        list.used = 0;
        list.data = g_api->mem_alloc(list.size + 1);
        if (!list.data) {
            sh_msg(ATTR_RED, M_CP_MEMORY);
            return SH_STATUS_ERROR;
        }
        rc = os32_ls(src, collect_entries_cb, &list);
    }
    if (rc < 0) {
        sh_msg(ATTR_RED, M_CP_READ_DIR,
                       src, fs_strerror(rc));
        if (list.data) g_api->mem_free(list.data);
        return SH_STATUS_ERROR;
    }
    if (exec_cmd_interrupted()) {
        g_api->mem_free(list.data);
        return SH_STATUS_ABORTED;
    }

    /* 宛先ディレクトリを作成。**戻り値を見る** — 作れていないのに中へ進むと
     * 親の下に中身が散る / 既存のファイルを潰す。
     * 既に在る**ディレクトリ**への上書きコピー (`cp -r a b` を 2 回打つ
     * 使い方) は今までどおり通す。呼び手 (cmd_cp) の file_kind_or_refuse は
     * 最上段の宛先しか見ていないので、EXIST のときはここで型を確かめる
     * (同名のファイルが在る / 型が分からない、なら中へ進まない)。 */
    rc = g_api->sys_mkdir(dst);
    if (rc != 0 && !(rc == OS32_ERR_EXIST && fs_path_kind(dst) == FS_KIND_DIR)) {
        sh_msg(ATTR_RED, M_CP_CREATE_DIR,
                       dst, fs_strerror(rc));
        g_api->mem_free(list.data);
        return SH_STATUS_ERROR;
    }

    OS32_Stat64 parent, child;
    int have_dev = g_api->sys_stat64(src, &parent, sizeof(parent)) == 0;
    /* 収集後にコピーを実行 */
    for (at = 0; at < list.used; at += strlen(list.data + at) + 1) {
        const char *name = list.data + at + 1;
        int is_dir = list.data[at] == 'd';
        if (exec_cmd_interrupted()) { status = SH_STATUS_ABORTED; break; }
        char src_path[PATH_MAX_LEN];
        char dst_path[PATH_MAX_LEN];

        /* I-3: 収まらない綴りは黙って切り詰めず飛ばす (別の宛先を潰さない) */
        if (fs_join_path(src_path, src, name) < 0 ||
            fs_join_path(dst_path, dst, name) < 0) {
            sh_msg(ATTR_RED, M_CP_PATH, name);
            status = SH_STATUS_ERROR;
            continue;
        }

        if (is_dir) {
            if ((have_dev && g_api->sys_stat64(src_path, &child, sizeof(child)) == 0)
                    ? child.st_dev != parent.st_dev : *g_api->vfs_devname(src_path)) {
                sh_msg(ATTR_RED, M_CP_MOUNT, src_path);
                continue;
            }
            if (do_copy_recursive_impl(src_path, dst_path, depth + 1) != 0)
                status = SH_STATUS_ERROR;
        } else {
            if (do_copy_file("cp", src_path, dst_path, NULL) != 0)
                status = SH_STATUS_ERROR;
        }
    }
    g_api->mem_free(list.data);
    return status;
}

static int do_copy_recursive(const char *src, const char *dst)
{
    return do_copy_recursive_impl(src, dst, 0);
}

static int cmd_cp(int argc, char **argv)
{
    int i, is_dest_dir, kind;
    int status = 0;
    int opt_recursive = 0;
    int file_start = 1;
    const char *dst;

    if (argc < 3) {
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }

    /* オプション解析 */
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] != '\0') {
            int j;
            for (j = 1; argv[i][j]; j++) {
                if (argv[i][j] == 'r' || argv[i][j] == 'R')
                    opt_recursive = 1;
            }
            file_start = i + 1;
        } else {
            break;
        }
    }

    if (argc - file_start < 2) {
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }

    dst = argv[argc - 1];
    kind = file_kind_or_refuse("cp", dst);
    if (FILE_KIND_UNKNOWN(kind)) return SH_STATUS_ERROR;
    is_dest_dir = (kind == FS_KIND_DIR);

    if (argc - file_start > 2 && !is_dest_dir) {
        sh_msg(ATTR_RED, M_CP_MULTIPLE);
        return SH_STATUS_USAGE;
    }

    /* 階層ごとの一覧に常駐シェルのヒープを残す。
     * 取れなければ、ファイルごとの確保が報告する。 */
    if (opt_recursive) (void)ensure_io_buf(IO_BUF_SMALL);

    for (i = file_start; i < argc - 1 && !exec_cmd_interrupted(); i++) {
        const char *src = argv[i];
        if (argv[i][0] == '-') continue; /* オプションをスキップ */

        /* 分からない入力はその 1 件だけ断る (不存在は do_copy_file が報告) */
        kind = file_kind_or_refuse("cp", src);
        if (FILE_KIND_UNKNOWN(kind)) { status = SH_STATUS_ERROR; continue; }

        if (kind == FS_KIND_DIR) {
            if (!opt_recursive) {
                sh_msg(ATTR_RED, M_CP_OMIT, src);
                status = SH_STATUS_ERROR;
                continue;
            }
            /* 再帰コピー */
            if (is_dest_dir) {
                char dpath[PATH_MAX_LEN];
                if (fs_join_path(dpath, dst, get_basename(src)) < 0) {
                    sh_msg(ATTR_RED, M_CP_PATH, src);
                    status = SH_STATUS_ERROR;
                    continue;
                }
                if (do_copy_recursive(src, dpath) != 0) status = SH_STATUS_ERROR;
            } else {
                if (do_copy_recursive(src, dst) != 0) status = SH_STATUS_ERROR;
            }
        } else {
            if (is_dest_dir) {
                char dpath[PATH_MAX_LEN];
                if (fs_join_path(dpath, dst, get_basename(src)) < 0) {
                    sh_msg(ATTR_RED, M_CP_PATH, src);
                    status = SH_STATUS_ERROR;
                    continue;
                }
                if (do_copy_file("cp", src, dpath, NULL) != 0) status = SH_STATUS_ERROR;
            } else {
                if (do_copy_file("cp", src, dst, NULL) != 0) status = SH_STATUS_ERROR;
            }
        }
    }
    release_io_buf();
    return status;
}

/* 1 件の移動: 同一 FS なら rename、FS をまたぐときだけコピー+削除。
 * 戻り値: 0 = 通った / 非 0 = 失敗 (赤字を 1 行出している)。 */
static int do_move_one(const char *src, const char *dpath)
{
    int rc, kind;

    if (refuse_same_file("mv", src, dpath)) return SH_STATUS_ERROR;

    rc = g_api->sys_rename(src, dpath);
    if (rc == 0) return 0;

    if (rc != OS32_ERR_INVAL) {
        sh_msg(ATTR_RED, M_MV_TO,
                       src, dpath, fs_strerror(rc));
        return SH_STATUS_ERROR;
    }

    /* OS32_ERR_INVAL = FS をまたぐ (または rename 非対応 FS)。
     * ディレクトリはコピーできないので拒否する。以前は無条件にコピー+削除で、
     * ディレクトリを渡すとディレクトリの生ブロックを新ファイルへ書き、
     * 元は消えないという壊れ方をしていた。種別が分からないときも断る
     * (ファイルと読んでコピー + unlink へ進まない) */
    kind = file_kind_or_refuse("mv", src);
    if (kind < 0) {
        if (kind == OS32_ERR_NOTFOUND)
            sh_msg(ATTR_RED, M_MV_FAILED,
                           src, fs_strerror(kind));
        return SH_STATUS_ERROR;
    }
    if (kind == FS_KIND_DIR) {
        sh_msg(ATTR_RED, M_MV_DIR,
            src, dpath);
        return SH_STATUS_ERROR;
    }
    if (do_copy_file("mv", src, dpath, NULL) != 0 || exec_cmd_interrupted())
        return SH_STATUS_ERROR;
    rc = g_api->sys_unlink(src);
    if (rc != 0) {
        sh_msg(ATTR_RED, M_MV_REMOVE,
                       src, fs_strerror(rc));
        return SH_STATUS_ERROR;
    }
    return 0;
}

static int cmd_mv(int argc, char **argv)
{
    int i, is_dest_dir, kind;
    int status = 0;
    const char *dst;

    if (argc < 3) {
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }

    dst = argv[argc - 1];
    kind = file_kind_or_refuse("mv", dst);
    if (FILE_KIND_UNKNOWN(kind)) return SH_STATUS_ERROR;
    is_dest_dir = (kind == FS_KIND_DIR);

    if (argc > 3 && !is_dest_dir) {
        sh_msg(ATTR_RED, M_MV_MULTIPLE);
        return SH_STATUS_USAGE;
    }

    for (i = 1; i < argc - 1 && !exec_cmd_interrupted(); i++) {
        const char *src = argv[i];

        if (is_dest_dir) {
            char dpath[PATH_MAX_LEN];
            if (fs_join_path(dpath, dst, get_basename(src)) < 0) {
                sh_msg(ATTR_RED, M_MV_PATH, src);
                status = SH_STATUS_ERROR;
                continue;
            }
            if (do_move_one(src, dpath) != 0) status = SH_STATUS_ERROR;
        } else {
            if (do_move_one(src, dst) != 0) status = SH_STATUS_ERROR;
        }
    }
    release_io_buf();
    return status;
}

static int cmd_rm(int argc, char **argv)
{
    int i;
    int status = 0;
    if (argc < 2) {
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }
    for (i = 1; i < argc; i++) {
        if (exec_cmd_interrupted()) return SH_STATUS_ABORTED;
        int kind = file_kind_or_refuse("rm", argv[i]);
        if (FILE_KIND_UNKNOWN(kind)) { status = SH_STATUS_ERROR; continue; }
        if (kind == FS_KIND_DIR) {
            sh_msg(ATTR_RED, M_RM_DIR, argv[i]);
            status = SH_STATUS_ERROR;
        } else {
            int ret = g_api->sys_unlink(argv[i]);
            if (ret != 0) {
                sh_msg(ATTR_RED, M_RM_FAILED,
                               argv[i], fs_strerror(ret));
                status = SH_STATUS_ERROR;
            }
        }
    }
    return status;
}
/* バッファを行番号付きで出力
 *
 * 行番号は**行の先頭で**出す。at_bol は「次に出す 1 バイトが行の先頭か」で、
 * cmd_cat が読み取りをまたいで持ち回る。これが 2 つの欠陥の直し:
 *   - 改行で終わるバッファの後ろで行番号を出さない (行がまだ始まっていない)
 *   - sys_read の切れ目が行の途中でも、そこで 1 行終わったことにしない
 * 改行で終わらないまま入力が尽きたときの行末の改行は cmd_cat が足す。 */
static void cat_with_linenum(const u8 *data, int len, unsigned long long *line_num, int *at_bol)
{
    int i, start;
    char num_buf[22];
    int nlen, j;

    i = 0;
    while (i < len && !exec_cmd_interrupted()) {
        if (*at_bol) {
            /* 行番号を出力 */
            char digits[21];
            const char *n = os32_decimal64(digits, *line_num);
            nlen = 0;
            for (j = (int)strlen(n); j < 6; j++) num_buf[nlen++] = ' ';
            while (*n) num_buf[nlen++] = *n++;
            num_buf[nlen++] = ' ';
            num_buf[nlen++] = ' ';
            g_api->sys_write(1, num_buf, nlen);
            *at_bol = 0;
        }

        /* 行の内容を出力 (改行があればそこまで、無ければバッファの終わりまで) */
        start = i;
        while (i < len && data[i] != '\n') i++;
        if (i < len) {
            i++;                    /* 改行も行の一部として出す */
            *at_bol = 1;
            (*line_num)++;
        }
        if (i > start) {
            g_api->sys_write(1, &data[start], i - start);
        }
    }
}

/* 開いた FD を 1 本ぶん流す。**FD は閉じない** — 持ち主 (呼び手) が閉じる。
 * io_buf は呼び手が ensure_io_buf() で用意しておくこと。
 * 行頭かどうかは**読み取りをまたいで**持ち回る (io_capacity の切れ目で
 * 行が終わったことにしないため)。終わりは sys_read が 0 以下を返したところ。 */
static void cat_stream(int fd, int show_linenum)
{
    unsigned long long line_num = 1;
    int at_bol = 1;
    int r;

    while (1) {
        if (exec_cmd_interrupted()) break;
        r = g_api->sys_read(fd, io_buf, io_capacity);
        if (r <= 0) break;

        if (show_linenum) {
            cat_with_linenum(io_buf, r, &line_num, &at_bol);
        } else {
            g_api->sys_write(1, io_buf, r);
        }
    }
    /* 最後が改行で終わらない入力の行末 (従来どおり改行を足す) */
    if (show_linenum && !at_bol) g_api->sys_write(1, "\n", 1);
}

static int cmd_cat(int argc, char **argv)
{
    int i;
    int status = 0;
    int show_linenum = 0;
    int file_start = 1;

    /* オプション解析 */
    if (argc > 1 && argv[1][0] == '-') {
        int j;
        for (j = 1; argv[1][j]; j++) {
            if (argv[1][j] == 'n') show_linenum = 1;
        }
        file_start = 2;
    }

    /* ファイル名が 1 つも無ければ**標準入力 (FD 0)** を読む。
     * `echo a | cat` も `cat < f` も、シェルの fd_redirect が FD 0 を
     * 差し替えたところをそのまま読むだけ — リダイレクト表には触らない。
     *   - FD 0 はシェルの持ち物なので **sys_close しない**。
     *   - 端末のままだと vfs_read_fd の TTY 経路に EOF が無く戻れないので、
     *     grep / hexdump と同じく sys_isatty(0) で使い方を出して止める。 */
    if (file_start >= argc) {
        if (g_api->sys_isatty(0)) {
            shell_print_help(argv[0]);
            return SH_STATUS_USAGE;
        }
        if (ensure_io_buf(IO_BUF_SMALL) < 0) {
            sh_msg(ATTR_RED, M_CAT_MEMORY);
            return SH_STATUS_ERROR;
        }
        cat_stream(0, show_linenum);
        release_io_buf();
        return 0;
    }

    for (i = file_start; i < argc && !exec_cmd_interrupted(); i++) {
        int fd;

        fd = g_api->sys_open(argv[i], KAPI_O_RDONLY | KAPI_O_LARGEFILE);
        if (fd < 0) {
            /* ディレクトリは open が OS32_ERR_ISDIR を返す (以前は生の
             * ディレクトリブロックを吐いていた) */
            sh_msg(ATTR_RED, 0, "cat: %s: %s\n", argv[i], fs_strerror(fd));
            status = SH_STATUS_ERROR;
            continue;
        }
        if (ensure_io_buf(IO_BUF_SMALL) < 0) {
            sh_msg(ATTR_RED, M_CAT_MEMORY);
            g_api->sys_close(fd);
            status = SH_STATUS_ERROR;
            continue;
        }

        cat_stream(fd, show_linenum);

        g_api->sys_close(fd);
        release_io_buf();
    }
    return status;
}

static int cmd_cat2(int argc, char **argv)
{
    return cmd_cat(argc, argv);
}

static int cmd_echo(int argc, char **argv)
{
    int i;
    for (i = 1; i < argc && !exec_cmd_interrupted(); i++) {
        int l = strlen(argv[i]);
        if (l > 0) {
            g_api->sys_write(1, argv[i], l);
        }
        if (i < argc - 1) g_api->sys_write(1, " ", 1);
    }
    g_api->sys_write(1, "\n", 1);
    return 0;
}

static const ShellCmd file_cmds[] = {
    { "cp",   cmd_cp,   "[-r] SRC DST / SRC... DIR", M_HELP_CP },
    { "mv",   cmd_mv,   "SRC DST / SRC... DIR", M_HELP_MV },
    { "rm",   cmd_rm,   "FILE...",              M_HELP_RM },
    { "cat",  cmd_cat,  "[-n] [FILE...]",       M_HELP_CAT },
    { "cat2", cmd_cat2, "[-n] [FILE...]",       M_HELP_CAT2 },
    { "echo", cmd_echo, "[args...] [> FILE]",   M_HELP_ECHO },
    { (const char *)0, 0, 0, 0, 0 }
};
void shell_cmd_file_init(void)
{
    os32_msg_bind("app:sh", sh_alloc, MSG_SH_BUF_BYTES);
    os32_msg_load();
    shell_register_cmds(file_cmds);
}
