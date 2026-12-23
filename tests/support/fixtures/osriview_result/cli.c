#include "os32api.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

static int record_output(FILE *stream, const char *format, ...)
{
    puts("output");
    va_list args;
    va_start(args, format);
    int rc = vfprintf(stream, format, args);
    va_end(args);
    return rc;
}

#define fprintf record_output
#define main osriview_main
#include "userland/cmds/osriview.c"
#undef main
#undef fprintf

static int result, started, owned, planar, scenario;
enum { CUI, GUI, GUI_PLANAR, BUSY };

static int enter(u32 mode, u32 *adapter, u32 *gen)
{
    puts("enter");
    if (mode != GFX2_ENTER_BUILTIN || !adapter || !gen || adapter == gen || owned)
        return OS32_ERR_INVAL;
    if (scenario == BUSY) return OS32_ERR_BUSY;
    *adapter = 7;
    *gen = 11;
    started = owned = 1;
    planar = scenario == GUI_PLANAR;
    return 0;
}

static int show(const char *path, u32 ms)
{
    puts("show");
    if (!started || !owned) return OS32_ERR_BUSY;
    if (planar) {
        puts("unbind");
        planar = 0;
    }
    printf("%s %u\n", path, (unsigned)ms);
    return result;
}

static int leave(u32 adapter)
{
    if (!owned || adapter != 7 || planar) {
        puts("invalid leave");
        return OS32_ERR_INVAL;
    }
    puts("leave");
    owned = 0;
    started = scenario != CUI;
    return 0;
}

int main(int argc, char **argv)
{
    KernelAPI api = {.sys_isatty = redirected, .gfx2_display_enter = enter, .osri_show = show, .gfx2_display_leave = leave };
    scenario = atoi(argv[1]);
    started = scenario != CUI;
    result = atoi(argv[2]);
    return osriview_main(argc - 2, argv + 2, &api);
}
