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
int wrap_sys_ls(const char *path, void *cb, void *ctx);
static int no_window(const char *path, u32 skip, OS32_LsPacket *out) { return OS32_ERR_INVAL; }
extern int blocks_read, cancel_listing;
void legacy_cooked_push(u16 entry);
enum { DATA, EOF_READ, CLOSE_OUT, VERIFY, BAD_SIZE, OPEN_FAIL, READ_FAIL, SHORT_WRITE, RENAME_FAIL, CLEANUP_FAIL, COMPLETE };
static int phase, removed_src, paths, dest_byte, work_byte, items, cleanup_message, verified_after_close;
KernelAPI *kapi;
static int request, reads, closes, printed, keys;
static u8 buffer[IO_BUF_SIZE];
static struct hwb_program program;
static int mask, script_read, samples, residual;
static u32 tick;
int start_input(void);
int begin_command(void);
int end_command(void);
void interrupt_listing(void);
int take_listing(void);
static int take(KbdPolicyAction *out, u32 max)
{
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
static int *output_byte;
static const char *expected_cleanup_path;
static int occupied_first, publish_interrupt, alias_source;
static int is_dest(const char *path) { return str_eq(get_basename(path), "dest"); }
static int open_file(const char *path, int mode)
{
    if (!mode) {
        alias_source = str_eq(path, "DEST");
        return 1;
    }
    if (occupied_first && str_eq(get_basename(path), "OS32CP00.TMP")) __builtin_trap();
    output_byte = is_dest(path) ? &dest_byte : &work_byte;
    *output_byte = 0;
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
    if (phase == READ_FAIL || phase == CLEANUP_FAIL) return OS32_ERR_IO;
    *(u8 *)buf = alias_source ? dest_byte : 42;
    return reads == 1 ? 1 : 0;
}
static char echo_out[4];
static u32 echo_size;
static int write_file(int fd, const void *buf, u32 size)
{
    if (fd == 1 && size <= sizeof(echo_out) - echo_size) {
        memcpy(echo_out + echo_size, buf, size);
        echo_size += size;
    }
    if (fd == 2) {
        if (phase == SHORT_WRITE) return 0;
        *output_byte = *(const u8 *)buf;
    }
    return size;
}

int run_echo(char *line)
{
    char *argv[MAX_ARGS], *allocated[MAX_ARGS];
    int argc = 0, count = 0;
    echo_size = 0;
    if (parse_args_and_glob(line, argv, &argc, MAX_ARGS, allocated, &count) ||
        argc != 2 || !str_eq(argv[0], "echo")) return 0;
    return !sh_run_builtin(cmd_echo, argc, argv) && echo_size == 3 &&
           echo_out[0] == 'o' && echo_out[1] == 'k' && echo_out[2] == '\n';
}
static void *allocate(u32 size) { return size == sizeof(program) ? (void *)&program : buffer; }
static void release(void *ptr) {}
static i32 yield(void) { return 0; }
static int now(u32 *lo, u32 *hi) { *lo = ++tick; *hi = 0; return 0; }
static void print(u8 attr, const char *fmt, ...)
{
    ++printed;
    if (str_eq(fmt, "%s  ")) ++items;
    if (str_eq(fmt, "%s: cannot remove '%s': %s\n")) {
        __builtin_va_list args;
        __builtin_va_start(args, fmt);
        (void)__builtin_va_arg(args, const char *);
        cleanup_message = str_eq(__builtin_va_arg(args, const char *), expected_cleanup_path);
        __builtin_va_end(args);
    }
    if (mask && hw_session.stopped) residual |= request;
}
static int tty(int fd) { return 1; }
static int key(void) { request = 1; return ++keys == 1 ? 'y' : 13; }
static void put(char ch, u8 attr) {}
int printf(const char *fmt, ...) { ++printed; return 0; }
void format_size(u32 size, char *buf, int cap) {}
const char *fs_strerror(int rc) { return "error"; }
int fs_same_file(const char *a, const char *b) { return 0; }

static int unlink_file(const char *path)
{
    if (str_eq(path, "source")) ++removed_src;
    else if (is_dest(path)) dest_byte = -1;
    else if (phase == CLEANUP_FAIL) return OS32_ERR_IO;
    else work_byte = -1;
    return 0;
}
static int rename_file(const char *old, const char *next)
{
    if (str_eq(old, "source")) return OS32_ERR_INVAL;
    if (!is_dest(next) || phase == RENAME_FAIL) return OS32_ERR_EXIST;
    if (publish_interrupt) request = 1;
    dest_byte = work_byte;
    work_byte = -1;
    return 0;
}
static int stat_file(const char *path, OS32_Stat *st)
{
    const char *base = get_basename(path);
    if (occupied_first && str_eq(base, "OS32CP00.TMP")) return 0;
    int work = str_eq(base, occupied_first ? "OS32CP01.TMP" : "OS32CP00.TMP");
    if (is_dest(path) && dest_byte < 0) return OS32_ERR_NOTFOUND;
    if (work && work_byte < 0) return OS32_ERR_NOTFOUND;
    if (phase == CLOSE_OUT && closes == 6) ++verified_after_close;
    st->st_size = work && phase == BAD_SIZE ? 0 : 1;
    if (phase == VERIFY && work) request = 1;
    return 0;
}
int fs_path_kind(const char *path)
{
    ++paths;
    return path[0] == '/' ? FS_KIND_DIR : FS_KIND_FILE;
}

const char *get_basename(const char *path)
{
    const char *base = path;
    for (; *path; ++path) if (*path == '/') base = path + 1;
    return base;
}
int fs_join_path(char *out, const char *dir, const char *name) { __builtin_trap(); }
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
    } else if (argc == 3) hp_ask_yes();
    return 0;
}

int probe(void)
{
    static KernelAPI api = {.version = KAPI_VERSION, .mem_free = release, .sys_time_now = now, .sys_yield = yield, .kbd_policy_command_begin = begin_command, .kbd_policy_command_end = end_command,
        .kbd_policy_action_read = take, .kdebug_call = access, .sys_open = open_file,
        .sys_rename = rename_file, .sys_unlink = unlink_file, .sys_stat = stat_file,
        .sys_close = close_file, .sys_read = read_file, .sys_write = write_file, .mem_alloc = allocate,
        .kprintf = print, .sys_isatty = tty, .kbd_getchar = key, .shell_putchar = put};
    char *args[] = {"cp"};
    char *copy[] = {"cp", "source", "dest"};
    char *move[] = {"mv", "source", "dest"};
    char *send[] = {"push", "source", "host:dest"};
    char *recv[] = {"recv", "host:source", "dest"};
    if (start_input()) return 10;
    g_api = kapi = &api;
    api.sys_ls = wrap_sys_ls;
    api.sys_ls_window = no_window;
    mount_listing();
    api.get_tick = get_tick;
    for (int i = 0; i < 4; ++i) {
        expected_cleanup_path = i == 2 ? "/host/OS32CP00.TMP" : "OS32CP00.TMP";
        for (phase = DATA; phase <= COMPLETE; ++phase) {
            dest_byte = 77;
            work_byte = -1;
            removed_src = reads = closes = cleanup_message = verified_after_close = 0;
            int rc = i == 0 ? sh_run_builtin(cmd_mv, 3, move) :
                     i == 1 ? sh_run_builtin(cmd_cp, 3, copy) :
                     sh_run_builtin(transfer_command, 3, i == 2 ? send : recv);
            int expected = phase <= VERIFY ? SH_STATUS_ABORTED :
                           phase == COMPLETE ? 0 : SH_STATUS_ERROR;
            if (rc != expected || dest_byte != (phase == COMPLETE ? 42 : 77) ||
                work_byte != (phase == CLEANUP_FAIL ? 0 : -1) ||
                removed_src != (i == 0 && phase == COMPLETE) ||
                closes != (phase == OPEN_FAIL ? 2 : 6) || verified_after_close ||
                (phase == DATA && reads != 1) ||
                (phase == CLEANUP_FAIL && !cleanup_message)) return 6;
        }
    }
    for (int i = 0; i < 2; ++i) {
        phase = i ? COMPLETE : OPEN_FAIL;
        reads = closes = 0;
        dest_byte = work_byte = -1;
        if (sh_run_builtin(cmd_cp, 3, copy) != (i ? 0 : SH_STATUS_ERROR) ||
            dest_byte != (i ? 42 : -1) || work_byte != -1) return 12;
    }
    /* FAT can resolve both spellings to one file and refuse replacement. */
    char *alias[] = {"cp", "DEST", "dest"};
    reads = 0;
    phase = RENAME_FAIL;
    dest_byte = 77;
    if (sh_run_builtin(cmd_cp, 3, alias) != SH_STATUS_ERROR ||
        dest_byte != 77 || work_byte != -1) return 13;

    /* A stop inside successful publication leaves both complete copies. */
    phase = COMPLETE;
    publish_interrupt = occupied_first = 1;
    removed_src = reads = 0;
    if (sh_run_builtin(cmd_mv, 3, move) != SH_STATUS_ABORTED ||
        removed_src || dest_byte != 42 || work_byte != -1) return 14;
    publish_interrupt = occupied_first = 0;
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
