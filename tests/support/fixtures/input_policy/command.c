#include "../fail.h"
#include "main.c"
#include "cmd_dir.c"
#include "cmd_file.c"
#include "cmd_hw.c"
#include "cmd_hdprep.c"

void physical_stop(void);
int finish_display(void);
u32 exec_hwb_abort_take(void);

int os32_help_show(const char *name) { __builtin_trap(); }
int transfer_command(int argc, char **argv);
int stop_prompt(void);
void mount_listing(void);
void mount_other_listings(void);
int wrap_sys_ls(const char *path, void *cb, void *ctx);
static int no_window(const char *path, u32 skip, OS32_LsPacket *out) { return OS32_ERR_INVAL; }
extern int blocks_read, cancel_listing;
void legacy_cooked_push(u16 entry);
enum { DATA, EOF_READ, CLOSE_OUT, VERIFY, BAD_SIZE, OPEN_FAIL, READ_FAIL, SHORT_WRITE, FULL_DISK, CLEANUP_FAIL, COMPLETE };
static int phase, removed_src, paths, dest_byte, items, cleanup_message, verified_after_close;
KernelAPI *kapi;
void os32_yield_tick(void) {}
static int ls_phase, after_verify, request, reads, closes, printed, keys;
static u8 buffer[IO_BUF_SIZE];
static struct hwb_program program;
static int alias_probe;
static int mask, script_read, samples, residual;
static u32 tick;
int start_input(void);
int begin_command(void);
int end_command(void);
void interrupt_listing(void);
int take_listing(void);
static int take(KbdPolicyAction *out, u32 max)
{
    if (after_verify > 0 && !--after_verify) request = 1;
    if (max != 1 || (!request && !take_listing())) return 0;
    request = 0;
    out->action = KBD_POLICY_ACTION_INTERRUPT;
    return 1;
}
static i32 access(u32 op, void *buf, u32 bytes)
{
    struct hw_req *r = buf;
    if (op != HW_OP || bytes != HW_REQ_BYTES) return -1;
    if (r->action == HW_READ) {
        if (!samples++) { request = mask & 1; if (mask & 2) { legacy_cooked_push('e'); physical_stop(); } }
        r->value = 0; r->status = HW_OK;
        return 0;
    }
    if (r->action != HW_POINT) return -1;
    r->value = exec_hwb_abort_take();
    r->status = HW_OK;
    return 0;
}
static const char *expected_cleanup_path;
static char temp_path[PATH_MAX_LEN];
static int temp_byte = -1, writing_temp, collision, info_calls, renamed, busy;
static int big, fat, ram, listed;
static unsigned long long remaining;
static unsigned progress_mib;
static int progress_line;
static int list_error;
static int big_window(const char *path, u32 skip, OS32_LsPacket *out)
{
    if (list_error) {
        *out = (OS32_LsPacket){.done = 1, .result = list_error};
        list_error = 0;
        return 0;
    }
    *out = (OS32_LsPacket){.count = 1, .done = 1, .result = str_eq(path, "/bad/") ? OS32_ERR_IO : 0,
        .entries = {{.name = "big", .size = 0x80000000, .size_hi = {2}}}};
    return 0;
}

static u32 available = 8, old_size = 1, new_size = 1, links = 1;
static i32 mem_stat(i32 id, void *out, u32 size)
{
    ((MemStat *)out)->phys_free_pages = 0;
    return 0;
}

static int fs_info(const char *path, u32 index, OS32_FsInfo *fs, u32 size)
{
    ++info_calls;
    fs->dev[0] = ram ? 'r' : 'h'; fs->dev[1] = 'd'; fs->dev[2] = '0'; fs->dev[3] = 0;
    fs->total_blocks = busy ? 0 : 64;
    fs->free_blocks = available;
    fs->block_size = 1024;
    return 0;
}

static int is_temp(const char *path)
{
    return !strncmp(get_basename(path), "~R", 2);
}

static int is_dest(const char *path) { return str_eq(get_basename(path), "dest"); }
static int readonly;
static int open_file(const char *path, int mode)
{
    if (!mask && !(mode & KAPI_O_LARGEFILE)) FAIL("large open");
    mode &= ~KAPI_O_LARGEFILE;
    if (!mode) return 1;
    writing_temp = is_temp(path);
    if (writing_temp) {
        if (mode != (KAPI_O_WRONLY | KAPI_O_CREAT) ||
            (collision && !str_eq(path, "~R000000.TMP"))) FAIL("temp name clobbered");
        if (phase == OPEN_FAIL) return OS32_ERR_IO;
        memcpy(temp_path, path, strlen(path) + 1);
        temp_byte = 0;
    } else {
        if (!is_dest(path)) FAIL("replace plan mismatch");
        if (readonly) return OS32_ERR_ROFS;
        if (dest_byte >= 0 && !(mode & KAPI_O_TRUNC))
            return phase == OPEN_FAIL ? OS32_ERR_IO : 2;
        if (phase != OPEN_FAIL || dest_byte < 0) dest_byte = 0;
    }
    return phase == OPEN_FAIL ? OS32_ERR_IO : 2;
}
static void close_file(int fd) { closes |= 1 << fd; if (phase == CLOSE_OUT && fd == 2) request = 1; }
static int read_file(int fd, void *buf, u32 size)
{
    if (mask) {
        static const char script[] = "poll 8 port 0 1 1 100 1 -> x\nend\n";
        if (script_read++) return 0;
        for (unsigned i = 0; i < sizeof(script) - 1; i++) ((char *)buf)[i] = script[i];
        return sizeof(script) - 1;
    }
    ++reads;
    if (phase == DATA || (phase == EOF_READ && reads == 2)) request = 1;
    if ((phase == READ_FAIL && (!big || progress_mib)) || phase == CLEANUP_FAIL)
        return OS32_ERR_IO;
    *(u8 *)buf = 42;
    if (big) {
        u32 n = remaining < size ? (u32)remaining : size;
        remaining -= n;
        return n;
    }
    return reads == 1 ? new_size : 0;
}
static int capture, flushes;
static char err_text[256];
static unsigned err_len;
FILE *stdout;
int fflush(FILE *stream) { flushes++; return 0; }
int snprintf(char *out, size_t size, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    FAIL_IF(size < 2 || !str_eq(fmt, "%d") || __builtin_va_arg(args, int) != 7, "number");
    __builtin_va_end(args);
    out[0] = '7';
    out[1] = 0;
    return 1;
}
static char echo_out[4];
static u32 echo_size;
static int write_file(int fd, const void *buf, u32 size)
{
    if (capture) {
        FAIL_IF(fd != 2 || flushes != 1 || size >= sizeof(err_text) - err_len, "stderr sink");
        memcpy(err_text + err_len, buf, size);
        err_len += size;
        return size;
    }
    if (fd == 1 && size <= sizeof(echo_out) - echo_size) {
        memcpy(echo_out + echo_size, buf, size);
        echo_size += size;
    }
    if (fd == 2) {
        if (phase == FULL_DISK && (!big || progress_mib)) return OS32_ERR_NOSPC;
        if (phase == SHORT_WRITE) return 0;
        if (writing_temp) temp_byte = *(const u8 *)buf;
        else dest_byte = *(const u8 *)buf;
    }
    return size;
}

int run_echo(char *line)
{
    char *argv[MAX_ARGS];
    struct sh_str *strings = NULL;
    int argc = 0;
    echo_size = 0;
    if (parse_args_and_glob(line, argv, &argc, MAX_ARGS, &strings) ||
        argc != 2 || !str_eq(argv[0], "echo")) return 0;
    return !sh_run_builtin(cmd_echo, argc, argv) && echo_size == 3 &&
           echo_out[0] == 'o' && echo_out[1] == 'k' && echo_out[2] == '\n';
}
static u32 list_size;
static void *allocate(u32 size) { list_size = size; return size == sizeof(program) ? (void *)&program : buffer; }
static u32 glob_storage[2][16];
static int taken, freed;
static void *glob_alloc(u32 size)
{
    FAIL_IF(taken >= 2 || size > sizeof(glob_storage[0]), "glob allocation");
    return glob_storage[taken++];
}
static void release(void *ptr)
{
    if (!taken) return;
    FAIL_IF(freed >= 2 || ptr != glob_storage[1 - freed], "glob release order");
    freed++;
}
static void nested_glob(int outer)
{
    char line[] = "echo /*";
    char *args[MAX_ARGS];
    struct sh_str *head = NULL;
    int argc;
    FAIL_IF(parse_args_and_glob(line, args, &argc, MAX_ARGS, &head) ||
            argc != 2 || !head || !str_eq(args[1], "/big"), "glob expansion");
    if (outer) nested_glob(0);
    free_strings(&head, NULL);
}
static i32 yield(void) { return 0; }
static int now(u32 *lo, u32 *hi) { *lo = ++tick; *hi = 0; return 0; }
static char diagnostic[256];
static unsigned used;
static void print(u8 attr, const char *fmt, ...)
{
    ++printed;
    if (str_eq(fmt, "\r  %s: %u / %u MiB")) {
        __builtin_va_list args;
        __builtin_va_start(args, fmt);
        const char *cmd = __builtin_va_arg(args, const char *);
        unsigned done = __builtin_va_arg(args, unsigned);
        unsigned total = __builtin_va_arg(args, unsigned);
        __builtin_va_end(args);
        progress_line = 1;
        progress_mib += 8;
        if (!str_eq(cmd, "cp") || done != progress_mib || total != 10240)
            FAIL("large progress");
    }
    if (str_eq(fmt, "  %s B  FILE  %s\n")) {
        __builtin_va_list args;
        __builtin_va_start(args, fmt);
        listed = str_eq(__builtin_va_arg(args, const char *), "10737418240");
        __builtin_va_end(args);
    }
    if (str_eq(fmt, "\n")) progress_line = 0;
    if (str_eq(fmt, "%s")) {
        if (progress_line) FAIL("diagnostic on progress line");
        __builtin_va_list args;
        __builtin_va_start(args, fmt);
        const char *part = __builtin_va_arg(args, const char *);
        while (*part && used < sizeof(diagnostic) - 1) diagnostic[used++] = *part++;
        diagnostic[used] = 0;
        __builtin_va_end(args);
    }
    if (str_eq(fmt, "%s  ")) ++items;
    if (mask && hw_session.stopped) residual |= request;
}
static int tty(int fd) { return !capture || fd != 2; }
static int key(void) { request = 1; return ++keys == 1 ? 'y' : 13; }
static void put(char ch, u8 attr) {}
int printf(const char *fmt, ...) { ++printed; return 0; }
int vfs_same_file(const char *a, const char *b);
static int compare_files(const char *a, const char *b)
{
    return alias_probe ? vfs_same_file(a, b) : 0;
}

static int unlink_file(const char *path)
{
    if (str_eq(path, "source")) ++removed_src;
    else if (str_eq(path, temp_path)) {
        if (phase == CLEANUP_FAIL) return OS32_ERR_IO;
        temp_byte = -1;
    } else __builtin_trap();
    return 0;
}
static int unlink_target(const char *path)
{
    if (!is_dest(path)) __builtin_trap();
    if (readonly) return OS32_ERR_ROFS;
    if (phase == CLEANUP_FAIL) return OS32_ERR_IO;
    dest_byte = -1;
    return 0;
}
static int rename_file(const char *old, const char *next)
{
    if (str_eq(old, temp_path) && is_dest(next)) {
        if (closes != 6 || temp_byte < 0) FAIL("replace plan mismatch");
        ++renamed;
        if (busy) return OS32_ERR_BUSY;
        dest_byte = temp_byte;
        temp_byte = -1;
        return 0;
    }
    if (!str_eq(old, "source") || !is_dest(next)) __builtin_trap();
    return OS32_ERR_INVAL;
}
static int seek_file(int fd, const OS32_Off64 *off, int whence, OS32_Off64 *out)
{
    if (fat && off->hi) return OS32_ERR_OVERFLOW;
    *out = *off;
    return 0;
}

static int host_stats, longer_stats;
static int stat_file(const char *path, OS32_Stat64 *st, u32 size)
{
    if (ls_phase == 2) request = 1;
    if (is_temp(path)) {
        if (collision && str_eq(path, "~RFFFFFF.TMP")) return 0;
        if (temp_byte < 0 || !str_eq(path, temp_path)) return OS32_ERR_NOTFOUND;
    }
    if (is_dest(path) && dest_byte < 0) return OS32_ERR_NOTFOUND;
    if (phase == CLOSE_OUT && closes == 6) ++verified_after_close;
    int host = str_eq(path, "/host"), longer = str_eq(path, "/a-longer-name");
    st->st_dev = host || longer ? 2 : 1;
    host_stats += host;
    longer_stats += longer;
    st->st_mode = OS_S_IFREG;
    st->st_nlink = links;
    st->st_ino = !fat;
    st->st_blocks = 2 * old_size;
    st->st_size_hi = big && (!is_dest(path) || closes == 6) ? 2 : 0;
    st->st_size_lo = is_dest(path) && !closes ? old_size : new_size;
    if ((is_dest(path) || is_temp(path)) && closes == 6) {
        if (phase == BAD_SIZE) st->st_size_lo = 0;
        if (phase == VERIFY) request = 1;
        if (phase == COMPLETE && after_verify == -1) after_verify = 2;
    }
    return 0;
}
int __wrap_fs_path_kind(const char *path)
{
    if (alias_probe) return FS_KIND_FILE;
    ++paths;
    if (ls_phase == 1) request = 1;
    return path[0] == '/' ? FS_KIND_DIR : FS_KIND_FILE;
}

int __wrap_fs_join_path(char *out, const char *dir, const char *name)
{
    if (!str_eq(name, "host") && !str_eq(name, "a-longer-name")) __builtin_trap();
    out[0] = '/';
    memcpy(out + 1, name, strlen(name) + 1);
    return 0;
}

static int root_entries = 1;
static int root_list(const char *path, void *cb, void *ctx)
{
    DirEntry_Ext e = { .name = "host", .type = OS32_FILE_TYPE_DIR };
    if (!str_eq(path, "/")) __builtin_trap();
    static const DirEntry_Ext longer = { .name = "a-longer-name", .type = OS32_FILE_TYPE_DIR };
    for (int i = 0; i < root_entries; ++i)
        ((DirCallback)cb)(i & 1 ? &longer : &e, ctx);
    return 0;
}
static int make_copy(const char *path) { return str_eq(path, "/copy") ? 0 : -1; }
static u32 get_tick(void) { return ++tick; }

static int command(int argc, char **argv)
{
    if (argc == 2) {
#ifdef SHELL_AS_APP
        struct ls_opts opts = {0};
        DirEntry_Ext e = {.name = "e"};
        vfs_ls_cb(&e, &opts);
        request = 1;
        vfs_ls_cb(&e, &opts);
#endif
    } else if (argc == 3) hp_ask_yes(0);
    return 0;
}

int probe(void)
{
    static KernelAPI api = {.version = KAPI_VERSION, .mem_stat = mem_stat, .mem_free = release, .sys_time_now = now, .sys_yield = yield, .kbd_policy_command_begin = begin_command, .kbd_policy_command_end = end_command,
        .kbd_policy_action_read = take, .kdebug_call = access, .sys_open = open_file,
        .sys_fs_info = fs_info, .sys_rename = rename_file, .sys_unlink = unlink_file, .sys_unlink_target = unlink_target, .sys_same_file = compare_files, .sys_stat64 = stat_file, .sys_lseek64 = seek_file,
        .sys_close = close_file, .sys_read = read_file, .sys_write = write_file, .mem_alloc = allocate,
        .kprintf = print, .sys_isatty = tty, .kbd_getchar = key, .shell_putchar = put};
    char *args[] = {"cp"};
    char *copy[] = {"cp", "source", "dest"};
    char *move[] = {"mv", "source", "dest"};
    char *send[] = {"push", "source", "host:dest"};
    char *recv[] = {"recv", "host:source", "dest"};
    if (start_input()) return 10;
    g_api = kapi = &api;
    api.sys_ls_window = big_window;
    capture = 1;
    const char *long_name = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-long-path";
    sh_msg(ATTR_RED, 0, "test %s %d", long_name, 7);
    FAIL_IF(printed || flushes != 1 ||
            !str_eq(err_text, "test abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-long-path 7"),
            "redirected diagnostic");
    sh_msg(ATTR_YELLOW, 0, "yellow");
    FAIL_IF(!printed || flushes != 1, "yellow diagnostic");
    capture = printed = 0;
    sh_msg(ATTR_RED, 0, "red");
    FAIL_IF(!printed || flushes != 1, "terminal diagnostic");
    printed = used = 0;
    api.mem_alloc = glob_alloc;
    nested_glob(1);
    FAIL_IF(taken != 2 || freed != 2, "nested glob cleanup");
    taken = 0;
    api.mem_alloc = allocate;
    if (sh_run_builtin(cmd_ls, 3, (char *[]){"ls", "-l", "/"}) || !listed)
        FAIL("large listing");
    listed = 0;
    list_error = OS32_ERR_STALE;
    if (sh_run_builtin(cmd_ls, 3, (char *[]){"ls", "-l", "/"}) || !listed)
        FAIL("ls swapped medium");
    list_error = OS32_ERR_IO;
    if (sh_run_builtin(cmd_ls, 1, (char *[]){"ls"}) != SH_STATUS_ERROR)
        FAIL("ls empty tray");
    char line[] = "echo /bad/*";
    char *words[MAX_ARGS];
    struct sh_str *strings = NULL;
    int argc = 0;
    printed = 0;
    if (parse_args_and_glob(line, words, &argc, MAX_ARGS, &strings) ||
        argc != 2 || !str_eq(words[1], "/bad/*") || strings || !printed)
        FAIL("glob_partial");
    api.sys_ls_window = no_window;
    api.get_tick = get_tick;
    api.sys_ls = root_list;
    api.sys_mkdir = make_copy;
    used = diagnostic[0] = 0;
    if (do_copy_recursive("/", "/copy") ||
        !str_eq(diagnostic, "cp -r: skipping mount point '/host'\n")) return 49;
    host_stats = longer_stats = 0;
    root_entries = 300; /* 件数の上限は無い */
    if (do_copy_recursive("/", "/copy") || host_stats != 150 || longer_stats != 150 ||
        list_size != 150 * (sizeof("dhost") + sizeof("da-longer-name")) + 1) FAIL("cp -r entry count");
    printed = 0;
    api.sys_ls = wrap_sys_ls;
    mount_listing();
    mount_other_listings();
    alias_probe = 1;
    char *alias[] = {"cp", "/fat/A.TXT", "/fat/a.txt"};
    used = diagnostic[0] = 0;
    if (sh_run_builtin(cmd_cp, 3, alias) != SH_STATUS_ERROR ||
        !str_eq(diagnostic, "cp: '/fat/A.TXT' and '/fat/a.txt' are the same file\n")) return 17;
    alias[0] = "mv";
    used = diagnostic[0] = 0;
    if (sh_run_builtin(cmd_mv, 3, alias) != SH_STATUS_ERROR ||
        !str_eq(diagnostic, "mv: '/fat/A.TXT' and '/fat/a.txt' are the same file\n")) return 18;
    alias_probe = 0;
    for (int i = 0; i < 4; ++i) {
        expected_cleanup_path = i == 2 ? "/host/dest" : "dest";
        for (int existing = 0; existing <= 1; ++existing) {
            for (phase = DATA; phase <= COMPLETE; ++phase) {
                temp_byte = -1;
                info_calls = renamed = 0;
                dest_byte = existing ? 77 : -1;
                removed_src = reads = closes = cleanup_message = verified_after_close = 0;
                used = diagnostic[0] = 0;
                int rc = i == 0 ? sh_run_builtin(cmd_mv, 3, move) :
                         i == 1 ? sh_run_builtin(cmd_cp, 3, copy) :
                         sh_run_builtin(transfer_command, 3, i == 2 ? send : recv);
                int expected = phase <= VERIFY ? SH_STATUS_ABORTED :
                               phase == COMPLETE ? 0 : SH_STATUS_ERROR;
                int byte = phase >= OPEN_FAIL && phase < COMPLETE ? 0 : 42;
                if (!existing && phase != COMPLETE && phase != CLEANUP_FAIL) byte = -1;
                if (existing && phase != COMPLETE) byte = 77;
                if (info_calls != (existing || phase != OPEN_FAIL) || renamed != (existing && phase == COMPLETE) ||
                    temp_byte != (existing && phase == CLEANUP_FAIL ? 0 : -1))
                    FAIL("replace plan mismatch");
                if (i == 1 && phase == FULL_DISK &&
                    !str_eq(diagnostic, "cp: write failed 'dest': No space left on device\n")) return 19;
                const char *prefix = ": cannot remove '";
                for (unsigned j = 0; j < used; j++) {
                    if (strncmp(diagnostic + j, prefix, strlen(prefix))) continue;
                    const char *path = diagnostic + j + strlen(prefix);
                    const char *expected_path = existing ? temp_path : expected_cleanup_path;
                    unsigned len = strlen(expected_path);
                    cleanup_message = !strncmp(path, expected_path, len) && path[len] == '\'';
                }
                if (rc != expected || dest_byte != byte ||
                    removed_src != (i == 0 && phase == COMPLETE) ||
                    closes != (phase == OPEN_FAIL ? 2 : 6) || verified_after_close ||
                    (phase == DATA && reads != 1) ||
                    cleanup_message != (phase == CLEANUP_FAIL)) return 6;
            }
        }
    }
    phase = COMPLETE;
    static const struct { const char *name; unsigned len; int program; } names[] = {
        {"a.bin", 5, 1}, {"A.BIN", 5, 1}, {"a.Bin", 5, 1}, {"a.binx", 5, 1},
        {".bin", 4, 0}, {".BIN", 4, 0}, {"a.bi", 4, 0}, {"abin", 4, 0}, {"a.binx", 6, 0},
    };
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (fe_is_program(names[i].name, names[i].len) != names[i].program)
            FAIL("program name mismatch");
    enum { EXT, FAT, RAM };
    static const struct { int old, size, free, nlink, replace, refuse, fs; } cases[] = {
        {1, 1, 1, 1, 1, 0, EXT}, {12, 12288, 12, 1, 1, 0, EXT},
        {1, 13312, 14, 1, 1, 0, EXT}, {0, 13312, 13, 1, 0, 1, EXT},
        {1, 13312, 13, 1, 0, 0, EXT}, {21, 20480, 0, 1, 0, 0, EXT},
        {1, 13312, 13, 1, 1, 0, FAT}, {1, 13312, 13, 1, 1, 0, RAM},
        {1, 1, 4, 1, 1, 0, EXT}, {1, 1, 4, 2, 0, 0, EXT}, {1, 1025, 0, 1, 0, 1, EXT},
        {2, 3072, 2, 1, 0, 0, EXT}, {12, 13312, 1, 1, 0, 1, EXT}, {1, 5120, 1, 2, 0, 1, EXT},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        fat = cases[i].fs == FAT;
        ram = cases[i].fs == RAM;
        old_size = cases[i].old;
        new_size = cases[i].size;
        available = cases[i].free;
        links = cases[i].nlink;
        dest_byte = 77;
        reads = closes = renamed = info_calls = used = 0;
        int rc = sh_run_builtin(cmd_cp, 3, copy);
        if (rc != (cases[i].refuse ? SH_STATUS_ERROR : 0) ||
            dest_byte != (cases[i].refuse ? 77 : 42) || info_calls != 1 ||
            renamed != cases[i].replace || temp_byte != -1 ||
            (cases[i].refuse && (reads || !str_eq(diagnostic,
             "cp: write failed 'dest': No space left on device\n")))) FAIL("replace plan mismatch");
    }
    // 10 GiB on a 32-bit destination. Even a direct overwrite must
    // preserve the original before the first read.
    fat = big = 1;
    new_size = 0x80000000u;
    reads = closes = used = 0;
    if (sh_run_builtin(cmd_cp, 3, copy) != SH_STATUS_ERROR || reads ||
        dest_byte != 77 || closes != 6 ||
        !str_eq(diagnostic, "cp: source: too large for dest\n"))
        FAIL("large destination limit");
    fat = 0;
    new_size = 1024;
    dest_byte = -1;
    reads = closes = used = 0;
    if (sh_run_builtin(cmd_cp, 3, copy) != SH_STATUS_ERROR || reads || dest_byte != -1 ||
        !str_eq(diagnostic, "cp: write failed 'dest': No space left on device\n"))
        FAIL("new file space check");
    readonly = 1;
    closes = used = 0;
    if (sh_run_builtin(cmd_cp, 3, copy) != SH_STATUS_ERROR || dest_byte != -1 || closes != 2 ||
        !str_eq(diagnostic, "cp: cannot create 'dest': Read-only file system\n"))
        FAIL("read-only copy message");
    readonly = 0;
    new_size = 0x80000000u;
    available = 12u << 20;
    // The fixture returns chunk lengths and touches only the first byte.
    reads = closes = 0;
    remaining = 10ULL << 30;
    if (sh_run_builtin(cmd_cp, 3, copy) || remaining || progress_mib != 10240 ||
        dest_byte != 42 || closes != 6) FAIL("large copy");
    for (int i = 0; i < 2; i++) {
        dest_byte = -1;
        phase = i ? FULL_DISK : READ_FAIL;
        progress_mib = reads = closes = used = 0;
        remaining = 10ULL << 30;
        if (sh_run_builtin(cmd_cp, 3, copy) != SH_STATUS_ERROR) FAIL("copy error status");
        if (progress_mib != 8) FAIL("copy error progress");
        if (!used) FAIL("copy error message");
    }
    phase = COMPLETE;
    dest_byte = -1;
    big = 0;
    available = 1;
    links = old_size = 1;
    new_size = 1024;
    reads = closes = 0;
    if (sh_run_builtin(cmd_cp, 3, copy) || dest_byte != 42) FAIL("one free direct block");
    fat = 1;
    new_size = 1;
    reads = closes = renamed = 0;
    if (sh_run_builtin(cmd_cp, 3, copy) || !renamed) FAIL("FAT table cost");
    fat = 0;
    dest_byte = 77;
    busy = 1;
    available = 0;
    reads = closes = renamed = 0;
    if (sh_run_builtin(cmd_mv, 3, move) != SH_STATUS_ERROR || !renamed ||
        dest_byte != 77 || temp_byte != -1 || removed_src) FAIL("replace plan mismatch");
    busy = 0;
    available = 8;
    collision = 1;
    tick = 0xfffffe;
    reads = closes = renamed = 0;
    if (sh_run_builtin(cmd_cp, 3, copy) || !renamed) FAIL("temp name clobbered");
    collision = 0;
    reads = closes = renamed = 0;
    if (sh_run_builtin(transfer_command, 2, (char *[]){"recv", "host:dest"}) ||
        !renamed || temp_path[0] != '~') FAIL("replace plan mismatch");
    after_verify = -1;
    removed_src = reads = closes = 0;
    if (sh_run_builtin(cmd_mv, 3, move) != SH_STATUS_ABORTED ||
        removed_src || dest_byte != 42) return 14;
    char *file[] = {"ls", "-l", "source"};
    for (ls_phase = 1; ls_phase <= 2; ++ls_phase) {
        printed = 0;
        if (sh_run_builtin(cmd_ls, ls_phase == 1 ? 2 : 3, ls_phase == 1 ? (char *[]){"ls", "source"} : file) != SH_STATUS_ABORTED || printed) return 15;
    }
    ls_phase = 0;
    printed = 0;
#ifdef SHELL_AS_APP
    if (sh_run_builtin(command, 2, args) != SH_STATUS_ABORTED || printed != 1) return 2;
#else
    char *dirs[] = {"ls", "/a", "/a"};
    paths = blocks_read = 0;
    if (sh_run_builtin(cmd_ls, 3, dirs) || paths != 2 || blocks_read != 8 || items != 8) return 11;
    dirs[2] = "/b";
    items = 0;
    cancel_listing = 1;
    paths = blocks_read = 0;
    int ls_result = sh_run_builtin(cmd_ls, 3, dirs);
    if (blocks_read != 1) return 20 + blocks_read;
    if (paths != 1) return 30 + paths;
    if (items || ls_result != SH_STATUS_ABORTED) return 7;
    char *media[] = {"ls", "/fat"};
    for (int iso = 0; iso <= 1; ++iso) {
        if (iso) media[1] = "/iso";
        for (cancel_listing = 0; cancel_listing <= 1; ++cancel_listing) {
            mount_other_listings();
            items = 0;
            int rc = sh_run_builtin(cmd_ls, 2, media);
            if (rc != (cancel_listing ? SH_STATUS_ABORTED : 0) ||
                items != !cancel_listing) return 16 + iso;
        }
    }
#endif
    if (sh_run_builtin(command, 3, args) != SH_STATUS_ABORTED || keys != 1) return 3;
    sh_command_active = 1;
    request = 1;
    physical_stop();
    u32 flag;
    if (hw_point(0, &flag) || !flag || request || exec_hwb_abort_take() || finish_display()) return 5;
    sh_command_active = sh_interrupted = 0;
    char *hw[] = {"hw", "run", "poll.hwb"};
    for (mask = 1; mask <= 3; ++mask) {
        script_read = samples = residual = 0;
        if (sh_run_builtin(shell_cmd_hw, 3, hw) != HWB_EXIT_ABORT || hw_session.rc != HWB_ABORT ||
            samples != 1 || residual || request || exec_hwb_abort_take() || sh_exit_flag || sh_command_active) return 4;
        if ((mask & 2) && !stop_prompt()) return 8;
    }
    return 0;
}
