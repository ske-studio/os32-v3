/* Test-only link of gui_demo. A visible window requires both stubs to initialize. */
#include "sndl.h"

int __real_main(int argc, char **argv, KernelAPI *api);

int __wrap_main(int argc, char **argv, KernelAPI *api)
{
    if (sndl_init(api)) return 1;
    return __real_main(argc, argv, api);
}
