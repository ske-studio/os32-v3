#include "os32api.h"
#include <unistd.h>

int command_main(int argc, char **argv, KernelAPI *api);

static const char *current_directory(void)
{
    static char path[OS32_MAX_PATH];
    return getcwd(path, sizeof(path));
}

int main(int argc, char **argv)
{
    KernelAPI api = {
        .sys_getcwd = current_directory,
        .sys_chdir = chdir,
        .sys_unlink = unlink,
    };
    return command_main(argc, argv, &api);
}
