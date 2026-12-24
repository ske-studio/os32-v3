#include "msg/os32_msg.h"
#include "os32api.h"
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

int command_main(int argc, char **argv, KernelAPI *api);

static const char *current_directory(void)
{
    static char path[OS32_MAX_PATH];
    return getcwd(path, sizeof(path));
}

/* Report the command line at the synchronous OS boundary. */
static int launch(const char *command)
{
    puts(command);
    return 0;
}

static int yields, polls;

static i32 request(const char *command)
{
    if (!getenv("GUI_PLAY")) return OS32_ERR_INVAL;
    puts(command);
    return 17;
}

static i32 yield_cpu(void)
{
    ++yields;
    return 0;
}

static i32 poll_child(i32 token, i32 *status)
{
    if (token != 17 || ++polls != yields || polls > 2) abort();
    *status = polls == 1 ? LAUNCH_ST_PENDING :
        getenv("NO_SLOT") ? LAUNCH_ST_FAILED | (-OS32_ERR_FULL) : LAUNCH_ST_DONE;
    return 0;
}

static int result(int *kind, int *code)
{
    *kind = getenv("LOAD_FAILED") ? EXEC_KIND_NOT_FOUND : EXEC_KIND_EXITED;
    if (getenv("ABORTED")) *kind = EXEC_KIND_ABORTED;
    if (getenv("FAULT")) *kind = EXEC_KIND_FAULT;
    if (getenv("INVALID")) *kind = EXEC_KIND_INVALID;
    *code = 7;
    return 0;
}

static int file_status(const char *path, OS32_Stat *entry)
{
    (void)entry;
    if (!strcmp(path, "/sys/lib/libos32snd.shlib")) return getenv("NO_SOUND") ? -1 : 0;
    return !strcmp(path, "/bin/mucomplay.bin") && !getenv("NO_PLAYER") ? 0 : -1;
}

int main(int argc, char **argv)
{
    KernelAPI api = {
        .sys_isatty = redirected,
        .sys_getcwd = current_directory,
        .sys_chdir = chdir,
        .sys_unlink = unlink,
        .launch_req = request,
        .launch_poll = poll_child,
        .sys_yield = yield_cpu,
        .exec_run = launch,
        .exec_last_result = result,
        .sys_stat = file_status,
    };
    return command_main(argc, argv, &api);
}

void rust_eh_personality(void) { abort(); }
