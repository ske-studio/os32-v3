/* One valid entry followed by a backend error must not look like EOF. */
#include "../fail.h"
#include "userland/shell/cmd_filer.c"
#include "userland/lib/filer/filer_core.c"

extern int main(int argc, char **argv, KernelAPI *api);
static int root_failed, continued, reasons, missing;

int os32_ls(const char *path, DirCallback cb, void *ctx)
{
    DirEntry_Ext e = {.name = "bad", .type = OS32_FILE_TYPE_DIR};
    if (!strcmp(path, "./bad")) return OS32_ERR_IO;
    if (!strcmp(path, "./ok")) {
        continued++;
        return 0;
    }
    cb(&e, ctx);
    if (root_failed) return OS32_ERR_IO;
    memcpy(e.name, "ok", 3);
    cb(&e, ctx);
    return 0;
}

static int tty(int fd) { return 0; }
int os32_help_show(const char *name) { __builtin_trap(); }
int printf(const char *fmt, ...) { return 0; }
void os32_msg_bind(const char *scope, void *(*alloc)(unsigned long), unsigned long cap) {}
const char *os32_msg(unsigned long id, const char *en)
{
    if (!strcmp(en, "I/O error")) reasons++;
    if (!strcmp(en, "  No matches found.\n")) missing++;
    return en;
}

int probe(void)
{
    static KernelAPI api = {.sys_isatty = tty};
    root_failed = 1;
    fl_state.cwd[0] = '/';
    fl_scan_dir();
    scan_directory("/");
    FAIL_IF(fl_state.count || !fl_state.error || strcmp(fl_state.error, "I/O error") ||
            filer.entry_count || list_error != OS32_ERR_IO, "filer_partial");
#ifdef MAN_LIST
    FAIL_IF(main(3, (char *[]){"man", "-k", "x"}, &api) != 1 || missing || reasons != 1,
            "man_list_failure");
    FAIL_IF(main(2, (char *[]){"man", "-l"}, &api) != 1 || reasons != 2, "man_list");
#else
    root_failed = 0;
    FAIL_IF(main(1, (char *[]){"walk"}, &api) != 1 || !continued || reasons != 1,
            "walk_after_failure");
#endif
    return 0;
}
