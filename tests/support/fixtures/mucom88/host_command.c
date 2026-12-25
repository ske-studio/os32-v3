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

int mucom_play_main(int argc, char **argv, KernelAPI *api)
{
    if (argc != 2 || strcmp(argv[0], "play") || !api) abort();
    puts(argv[1]);
    return 7;
}

int main(int argc, char **argv)
{
    KernelAPI api = {
        .sys_isatty = redirected,
        .sys_getcwd = current_directory,
        .sys_chdir = chdir,
        .sys_unlink = unlink,
    };
    return command_main(argc, argv, &api);
}

void rust_eh_personality(void) { abort(); }
