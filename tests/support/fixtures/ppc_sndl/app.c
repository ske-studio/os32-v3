#include "sndl.h"
#ifdef WITH_GUI
#include "os32_gui_shared.h"
static volatile OS32Import gui __attribute__((section(".os32_imports"), aligned(4))) =
    {"libos32gui", GUI_PROTO_VERSION, 0};
#endif
volatile unsigned resume_probe;

int main(int argc, char **argv, KernelAPI *api)
{
#ifdef WITH_GUI
    if (!gui.base) return 1;
#endif
    (void)argc;
    (void)argv;
    api->kprintf(7, "probe ready\n");
    while (!resume_probe) {}
#ifndef PLAIN
    if (sndl_init(api)) return 1;
#endif
    api->kprintf(7, "probe done\n");
    return 0;
}
