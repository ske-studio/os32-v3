/* ======================================================================== */
/*  FD_REDIRECT.C -- FD 0/1/2 リダイレクト管理                               */
/*                                                                          */
/*  標準入出力 (stdin/stdout/stderr) をファイルやメモリバッファに             */
/*  リダイレクトするためのカーネルモジュール。                                */
/*                                                                          */
/*  vfs_fd.c の vfs_read_fd()/vfs_write_fd() から呼び出され、                */
/*  リダイレクト先への透過的な入出力切り替えを提供する。                      */
/* ======================================================================== */

#include "fd_redirect.h"
#include "vfs.h"
#include "pgalloc.h"
#include "memmap.h"
#include "kstring.h"
#include "os32_kapi_shared.h"

/* 現在と退避中の FD が共有するリダイレクト先の実体 */
static FdRedirect redir_target[FD_REDIRECT_NEST];
/* 現在と退避中の cur と saved が持つ参照。0 の枠は再利用できる。 */
static u8 redir_refs[FD_REDIRECT_NEST];
static FdRedirectState redir_now;

/* Buffer write refusals (including a failed per-page recheck), not capacity
 * truncation or read/registration failures. Diagnostic only; no KAPI. */
volatile u32 redir_refuse_count;

/* 現在のリソース所有者 (exec ネスト深度)。exec.c がレベル遷移時に更新する */
static int cur_res_owner = 0;

void res_owner_set(int owner) { cur_res_owner = owner; }
int  res_owner_get(void)      { return cur_res_owner; }

/* ======================================================================== */
/*  初期化                                                                  */
/* ======================================================================== */

void fd_redirect_init(void)
{
    redir_now = (FdRedirectState){0};
    for (int i = 0; i < FD_REDIRECT_NEST; i++) redir_refs[i] = 0;
}

static FdRedirect *redir_current(int fd)
{
    u8 id = redir_now.cur[fd];
    return id ? &redir_target[id - 1] : (FdRedirect *)0;
}

#define SPILL_BYTES (64 * 1024)
#define SPILL_PAGES 16
#define SPILL_DATA (SPILL_BYTES - 4)
#define SPILL_RESERVE 1024  /* 4 MiB */
#define SPILL_PREFIX "/tmp/os32-pipe"
#define SPILL_PATH SPILL_PREFIX "0.tmp"

typedef struct {
    u32 first, last;       /* 物理番地。各塊の末尾に次の番地を置く */
    u32 used, pos;         /* 最後の塊の使用量、読み中の塊の位置 */
    u32 stage, stage_len;  /* ファイルへの書き溜め */
    int fd;
    u8 rewound;
} Spill;

static Spill spill[FD_REDIRECT_NEST];

static void spill_path(Spill *s, char *path)
{
    path[sizeof(SPILL_PREFIX) - 1] = '0' + (s - spill);
}

static u32 *spill_link(u32 pa)
{
    return P2V(pa + SPILL_DATA);
}

static void spill_drop_first(Spill *s)
{
    u32 pa = s->first;
    s->first = *spill_link(pa);
    if (!s->first) s->last = 0;
    s->pos = 0;
    pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, pa / PAGE_SIZE, SPILL_PAGES);
}

static void spill_release(Spill *s, int close_file)
{
    while (s->first) spill_drop_first(s);
    if (s->stage)
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, s->stage / PAGE_SIZE, SPILL_PAGES);
    if (s->fd) {
        char path[] = SPILL_PATH;
        spill_path(s, path);
        if (close_file) vfs_close(s->fd);
        vfs_rm(path);
    }
    *s = (Spill){0};
}

static u32 stage_copy(Spill *s, const void *src, u32 size)
{
    u32 count = SPILL_BYTES - s->stage_len;
    if (count > size) count = size;
    kmemcpy(P2V(s->stage + s->stage_len), src, count);
    s->stage_len += count;
    return count;
}

static int stage_flush(Spill *s, int fd)
{
    u32 size = s->stage_len;
    if (!size) return 0;
    int rc = vfs_write_fd(fd, P2V(s->stage), size);
    s->stage_len = 0;
    if (rc < 0) return rc;
    return (u32)rc < size ? OS32_ERR_NOSPC : 0;
}

static int spill_flush(Spill *s, int owner)
{
    if (!s->fd) {
        char path[] = SPILL_PATH;
        spill_path(s, path);
        int saved = res_owner_get();
        res_owner_set(owner);
        int fd = vfs_open(path, O_RDWR | O_CREAT | O_TRUNC | KAPI_O_LARGEFILE);
        res_owner_set(saved);
        if (fd < 0) return fd;
        s->fd = fd;
    }
    return stage_flush(s, s->fd);
}

static int spill_write(Spill *s, int owner, const u8 *src, u32 size)
{
    while (size) {
        /* 書き溜めに移った後は、空きが増えても列には戻らない。 */
        if (!s->stage && (!s->last || s->used == SPILL_DATA)) {
            u32 pa = 0;
            if (pgalloc_free_pages() >= SPILL_RESERVE + SPILL_PAGES)
                pa = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, SPILL_PAGES);
            if (pa) {
                *spill_link(pa) = 0;
                if (s->last) *spill_link(s->last) = pa;
                else s->first = pa;
                s->last = pa;
                s->used = 0;
            } else {
                s->stage = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, SPILL_PAGES);
                if (!s->stage) return OS32_ERR_NOSPC;
            }
        }
        if (s->stage && s->stage_len == SPILL_BYTES) {
            int rc = spill_flush(s, owner);
            if (rc < 0) return rc;
        }
        u32 count;
        if (s->stage) {
            count = stage_copy(s, src, size);
        } else {
            count = SPILL_DATA - s->used;
            if (count > size) count = size;
            kmemcpy(P2V(s->last + s->used), src, count);
            s->used += count;
        }
        src += count;
        size -= count;
    }
    return 0;
}

static int spill_read(Spill *s, void *buf, u32 size)
{
    if (s->first) {
        u32 end = s->first == s->last ? s->used : SPILL_DATA;
        if (size > end - s->pos) size = end - s->pos;
        kmemcpy(buf, P2V(s->first + s->pos), size);
        s->pos += size;
        if (s->pos == end) spill_drop_first(s);
        return size;
    }
    if (s->fd) {
        if (!s->rewound) {
            u64 offset;
            int rc = vfs_seek64(s->fd, 0, SEEK_SET, &offset);
            if (rc < 0) return rc;
            s->rewound = 1;
        }
        int rc = vfs_read_fd(s->fd, buf, size);
        if (rc) return rc;
    }
    if (size > s->stage_len - s->pos) size = s->stage_len - s->pos;
    if (size) kmemcpy(buf, P2V(s->stage + s->pos), size);
    s->pos += size;
    return size;
}

/* ファイルとパイプは同じ宛先の枠を使う。複製した FD もこの枠を共有する。 */
static Spill *file_stage(FdRedirect *r)
{
    return &spill[r - redir_target];
}

static int file_flush(FdRedirect *r)
{
    int rc = stage_flush(file_stage(r), r->file_fd);
    if (rc < 0 && !r->write_error) r->write_error = rc;
    return rc;
}

static void redir_release(u8 id, int close_file)
{
    if (!id || --redir_refs[id - 1]) return;
    FdRedirect *r = &redir_target[id - 1];
    if (close_file && r->target_type == FD_TARGET_FILE) {
        file_flush(r);
        vfs_close(r->file_fd);
    }
    spill_release(&spill[id - 1], close_file);
}

static void redir_drop(int fd)
{
    redir_release(redir_now.cur[fd], 1);
    redir_now.cur[fd] = 0;
}

static int redir_replace(int fd)
{
    redir_drop(fd);
    for (int i = 0; i < FD_REDIRECT_NEST; i++)
        if (!redir_refs[i]) return i;
    return OS32_ERR_FULL;
}

int fd_redirect_push(int fd, int src_fd)
{
    if ((unsigned)fd >= FD_REDIRECT_SLOTS || (unsigned)src_fd >= FD_REDIRECT_SLOTS)
        return OS32_ERR_INVAL;
    int d = redir_now.depth[fd];
    if (d == FD_REDIRECT_NEST) return OS32_ERR_FULL;
    u8 id = redir_now.cur[src_fd];
    redir_now.saved[fd][d] = redir_now.cur[fd];
    redir_now.pusher[fd][d] = cur_res_owner;
    redir_now.depth[fd]++;
    redir_now.cur[fd] = id;
    if (id) redir_refs[id - 1]++;
    return 0;
}

/* ======================================================================== */
/*  リダイレクト設定                                                        */
/* ======================================================================== */

int fd_redirect_to_file(int fd, const char *path, int mode)
{
    int file_fd;
    int open_mode;

    if (fd < 0 || fd >= FD_REDIRECT_SLOTS) return -1;
    if (!path) return -1;

    /* オープンモードを決定 */
    if (mode == FD_REDIR_READ) {
        open_mode = O_RDONLY;
    } else if (mode == FD_REDIR_APPEND) {
        open_mode = O_WRONLY | O_CREAT;
    } else if (mode == FD_REDIR_WRITE) {
        /* FD_REDIR_WRITE: 上書き */
        open_mode = O_WRONLY | O_CREAT | O_TRUNC;
    } else return VFS_ERR_INVAL;

    int slot = redir_replace(fd);
    if (slot < 0) return slot;
    file_fd = vfs_open(path, open_mode | KAPI_O_LARGEFILE);
    if (file_fd < 0) return file_fd;

    /* 追記モードの場合、末尾にシーク */
    if (mode == FD_REDIR_APPEND) {
        u64 end;
        int rc = vfs_seek64(file_fd, 0, SEEK_END, &end);
        if (rc < 0) {
            vfs_close(file_fd);
            return rc;
        }
    }

    redir_target[slot] = (FdRedirect){
        .target_type = FD_TARGET_FILE, .owner = cur_res_owner, .file_fd = file_fd
    };
    if (mode != FD_REDIR_READ)
        spill[slot].stage = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, SPILL_PAGES);
    redir_refs[slot] = 1;
    redir_now.cur[fd] = slot + 1;
    return 0;
}

int fd_redirect_to_buffer(int fd, u8 *buf, u32 size, u32 len)
{
    RedirAccess access;

    if (fd < 0 || fd >= FD_REDIRECT_SLOTS) return -1;
    if (!buf || size == 0 || len > size || size - 1 > ~(u32)0 - (u32)(uptr)buf)
        return -1;
    if (!redir_access_capture(&access) ||
        !redir_access_check(&access, (u32)(uptr)buf, size, 1)) return -1;

    /* 既存のリダイレクトを解除 */
    int slot = redir_replace(fd);
    if (slot < 0) return slot;

    redir_target[slot] = (FdRedirect){
        .target_type = FD_TARGET_BUFFER, .owner = cur_res_owner, .file_fd = -1, .buffer = buf,
        .buf_capacity = size, .buf_len = len, .access = access
    };
    redir_refs[slot] = 1;
    redir_now.cur[fd] = slot + 1;
    return 0;
}

/* ======================================================================== */
/*  リダイレクト解除                                                        */
/* ======================================================================== */

static int redir_pushed_by(int fd, int owner)
{
    int d = redir_now.depth[fd];
    return d && redir_now.pusher[fd][d - 1] == owner;
}

static void redir_pop(int fd)
{
    redir_drop(fd);
    redir_now.cur[fd] = redir_now.saved[fd][--redir_now.depth[fd]];
}

void fd_redirect_reset(int fd)
{
    if ((unsigned)fd >= FD_REDIRECT_SLOTS) return;
    if (redir_pushed_by(fd, cur_res_owner)) redir_pop(fd);
    else redir_drop(fd);
}

void fd_redirect_flush_all(void)
{
    for (int i = 0; i < FD_REDIRECT_NEST; i++) {
        FdRedirect *r = &redir_target[i];
        if (redir_refs[i] && r->target_type == FD_TARGET_FILE) file_flush(r);
    }
}

void fd_redirect_reset_owned(int owner)
{
    for (int fd = 0; fd < FD_REDIRECT_SLOTS; fd++) {
        while (redir_pushed_by(fd, owner)) redir_pop(fd);
        FdRedirect *r = redir_current(fd);
        if (r && r->owner == owner) redir_drop(fd);
    }
    /* park 中の表はここでは外れず、vfs_close_owned の後に破棄される。 */
    fd_redirect_flush_all();
}

/* ======================================================================== */
/*  状態問い合わせ                                                          */
/* ======================================================================== */

/* fd 0/1/2 の種別を答える**唯一の場所** ([C4]、票 TASK_FSTAT_REDIR §3-1)。
 * 契約は fd_redirect.h のコメントにある。ここを変えれば isatty も fstat も
 * fd_is_redirected も一緒に動く — 片方だけ直せない形にするための 1 本。 */
u16 fd_redirect_ifmt(int fd, int *out_file_fd)
{
    if (out_file_fd) *out_file_fd = -1;
    if (fd < 0 || fd >= FD_REDIRECT_SLOTS) return OS_S_IFCHR;

    FdRedirect *r = redir_current(fd);
    if (!r) return OS_S_IFCHR;
    switch (r->target_type) {
    case FD_TARGET_FILE:
        if (out_file_fd) {
            file_flush(r);
            *out_file_fd = r->file_fd;
        }
        return OS_S_IFREG;
    case FD_TARGET_BUFFER:
        /* パイプは名前を持たない FIFO。**キャラクタデバイスではない** —
         * S_IFCHR と答えると isatty() が 0 を返すのと食い違う。 */
        return OS_S_IFIFO;
    default:
        return OS_S_IFCHR;
    }
}

int fd_is_redirected(int fd)
{
    if (fd < 0 || fd >= FD_REDIRECT_SLOTS) return 0;
    return (fd_redirect_ifmt(fd, (int *)0) != OS_S_IFCHR);
}

/* ======================================================================== */
/*  リダイレクト先への読み書き                                              */
/* ======================================================================== */

int fd_redirect_read(int fd, void *buf, u32 size)
{
    FdRedirect *r;

    if (fd < 0 || fd >= FD_REDIRECT_SLOTS) return -1;
    r = redir_current(fd);
    if (!r) return -1;

    if (r->target_type == FD_TARGET_FILE) {
        file_flush(r);
        return vfs_read_fd(r->file_fd, buf, size);
    }

    if (r->target_type == FD_TARGET_BUFFER) {
        u32 avail, count;
        if (r->buf_pos > r->buf_len || r->buf_len > r->buf_capacity) return -1;
        if (!size) return 0;
        avail = r->buf_len - r->buf_pos;
        if (!avail) return spill_read(&spill[redir_now.cur[fd] - 1], buf, size);
        count = (size < avail) ? size : avail;
        return redir_access_copy(&r->access, r->buffer, &r->buf_pos,
                                 buf, count, 0);
    }

    return -1; /* コンソールモードでは呼ばれないはず */
}

int fd_redirect_buf_write_ok(const FdRedirect *r, u32 to_write)
{
    if (!r || r->buf_len > r->buf_capacity ||
        to_write > r->buf_capacity - r->buf_len ||
        r->buf_len > ~(u32)0 - (u32)(uptr)r->buffer) return 0;
    return redir_access_check(&r->access, (u32)(uptr)r->buffer + r->buf_len,
                              to_write, 1);
}

int fd_redirect_write(int fd, const void *buf, u32 size)
{
    FdRedirect *r;

    if (fd < 0 || fd >= FD_REDIRECT_SLOTS) return -1;
    r = redir_current(fd);
    if (!r) return -1;

    if (r->target_type == FD_TARGET_FILE) {
        Spill *s = file_stage(r);
        if (!size || size >= SPILL_BYTES) {
            int error = file_flush(r);
            if (!size) return r->write_error;
            if (error < 0) return error;
        } else if (s->stage) {
            u32 count = stage_copy(s, buf, size);
            if (s->stage_len == SPILL_BYTES) {
                int error = file_flush(r);
                if (error < 0) return error;
            }
            if (count < size) stage_copy(s, (const u8 *)buf + count, size - count);
            return size;
        }

        int rc = vfs_write_fd(r->file_fd, buf, size);
        if (!r->write_error && (rc < 0 || (u32)rc < size))
            r->write_error = rc < 0 ? rc : OS32_ERR_NOSPC;
        return rc;
    }

    if (r->target_type == FD_TARGET_BUFFER) {
        u32 space, count;
        int rc;
        if (r->write_error || !size) return r->write_error;
        if (r->buf_pos > r->buf_len || r->buf_len > r->buf_capacity) {
            redir_refuse_count++;
            return -1;
        }
        space = r->buf_capacity - r->buf_len;
        count = (size < space) ? size : space;
        rc = redir_access_copy(&r->access, r->buffer, &r->buf_len,
                               (void *)buf, count, 1);
        if (rc < 0 || (u32)rc < count) {
            redir_refuse_count++;
            return rc;
        }
        if (count == size) return rc;
        rc = spill_write(&spill[redir_now.cur[fd] - 1], r->owner,
                         (const u8 *)buf + count, size - count);
        if (rc < 0) {
            r->write_error = rc;
            return rc;
        }
        return size;
    }

    return -1;
}

/* ======================================================================== */
/*  パイプバッファ情報取得                                                  */
/* ======================================================================== */

u32 fd_redirect_get_buf_len(int fd)
{
    if (fd < 0 || fd >= FD_REDIRECT_SLOTS) return 0;
    FdRedirect *r = redir_current(fd);
    return r && r->target_type == FD_TARGET_BUFFER ? r->buf_len : 0;
}

/* park と resume は参照を移すだけで、数を変えない。 */
void fd_redirect_save(FdRedirectState *out)
{
    if (!out) return;
    *out = redir_now;
    redir_now = (FdRedirectState){0};
}

void fd_redirect_restore(FdRedirectState *in)
{
    if (!in) return;
    redir_now = *in;
    *in = (FdRedirectState){0};
}

void fd_redirect_clear_state(FdRedirectState *st)
{
    if (!st) return;
    for (int fd = 0; fd < FD_REDIRECT_SLOTS; fd++) {
        redir_release(st->cur[fd], 0);
        for (int i = 0; i < st->depth[fd]; i++)
            redir_release(st->saved[fd][i], 0);
    }
    *st = (FdRedirectState){0};
}

int fd_redirect_state_active(const FdRedirectState *st, int fd)
{
    if (!st || fd < 0 || fd >= FD_REDIRECT_SLOTS) return 0;
    return st->cur[fd] != 0;
}
