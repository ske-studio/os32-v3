#include "main.c"
#include "cmd_file.c"
#include "cmd_dir.c"
#include "cmd_hw.c"
#include "cmd_hdprep.c"

void physical_stop(void);
int finish_display(void);
u32 exec_hwb_abort_take(void);

static int request, reads, closes, printed, keys;
static u8 buffer[IO_BUF_SIZE];
static struct hwb_program program;
static int mask, script_read, samples, residual;
static u32 tick;
static int policy(void) { return 0; }
static int take(KbdPolicyAction *out, u32 max)
{
    if (!request || max != 1) return 0;
    request = 0;
    out->action = KBD_POLICY_ACTION_INTERRUPT;
    return 1;
}
static i32 access(u32 op, void *buf, u32 bytes)
{
    struct hw_req *r = buf;
    if (op != HW_OP || bytes != HW_REQ_BYTES) return -1;
    if (r->action == HW_READ) {
        if (!samples++) { request = mask & 1; if (mask & 2) physical_stop(); }
        r->value = 0; r->status = HW_OK;
        return 0;
    }
    if (r->action != HW_POINT) return -1;
    r->value = exec_hwb_abort_take();
    r->status = HW_OK;
    return 0;
}
static int open_file(const char *path, int mode) { return mode ? 2 : 1; }
static void close_file(int fd) { closes |= 1 << fd; }
static int read_file(int fd, void *buf, u32 size)
{
    if (mask) {
        static const char script[] = "poll 8 port 0 1 1 100 1 -> x\nend\n";
        if (script_read++) return 0;
        for (unsigned i = 0; i < sizeof(script) - 1; i++) ((char *)buf)[i] = script[i];
        return sizeof(script) - 1;
    }
    request = 1;
    return ++reads == 1 ? 1 : 0;
}
static int write_file(int fd, const void *buf, u32 size) { return size; }
static void *allocate(u32 size) { return size == sizeof(program) ? (void *)&program : buffer; }
static void release(void *ptr) {}
static i32 yield(void) { return 0; }
static int now(u32 *lo, u32 *hi) { *lo = ++tick; *hi = 0; return 0; }
static void print(u8 attr, const char *fmt, ...)
{
    ++printed;
    if (mask && hw_session.stopped) residual |= request;
}
static int tty(int fd) { return 1; }
static int key(void) { request = 1; return ++keys == 1 ? 'y' : 13; }
static void put(char ch, u8 attr) {}
int printf(const char *fmt, ...) { ++printed; return 0; }
void format_size(u32 size, char *buf, int cap) {}
const char *fs_strerror(int rc) { return "error"; }
int fs_same_file(const char *a, const char *b) { return 0; }
#ifdef SHELL_AS_APP
void sh_erase_cells(char removed) {}
#endif

static int command(int argc, char **argv)
{
    if (argc == 1) return do_copy_file("cp", "source", "dest");
    if (argc == 2) {
        struct ls_opts opts = {0};
        DirEntry_Ext e = {.name = "e"};
        vfs_ls_cb(&e, &opts);
        request = 1;
        vfs_ls_cb(&e, &opts);
    } else if (argc == 3) hp_ask_yes();
    return 0;
}

int probe(void)
{
    static KernelAPI api = {.version = KAPI_VERSION, .mem_free = release, .sys_time_now = now, .sys_yield = yield, .kbd_policy_command_begin = policy, .kbd_policy_command_end = finish_display,
        .kbd_policy_action_read = take, .kdebug_call = access, .sys_open = open_file,
        .sys_close = close_file, .sys_read = read_file, .sys_write = write_file, .mem_alloc = allocate,
        .kprintf = print, .sys_isatty = tty, .kbd_getchar = key, .shell_putchar = put};
    char *args[] = {"cp"};
    g_api = &api;
    if (sh_run_builtin(command, 1, args) != SH_STATUS_ABORTED || reads != 1 || closes != 6) return 1;
    if (sh_run_builtin(command, 2, args) != SH_STATUS_ABORTED || printed != 1) return 2;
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
    }
    return 0;
}
