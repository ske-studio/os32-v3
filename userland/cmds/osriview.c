#include "os32api.h"
#include "msg/os32_msg.h"
#include "msg_osriview.h"
#include <stdio.h>

static const char *result_message(int rc)
{
    switch (rc) {
    case 0:                 return os32_msg(M_FINISHED);
    case 1:                 return os32_msg(M_CANCELLED);
    case OS32_ERR_INVAL:    return os32_msg(M_INVALID);
    case OS32_ERR_NOTFOUND: return os32_msg(M_MISSING);
    case OS32_ERR_IO:       return os32_msg(M_IO);
    case OS32_ERR_NOSPC:    return os32_msg(M_RESOURCES);
    case OS32_ERR_NOSYS:    return os32_msg(M_UNSUPPORTED);
    case OS32_ERR_BUSY:     return os32_msg(M_BUSY);
    case OS32_ERR_AGAIN:    return os32_msg(M_RETRY);
    default:                return os32_msg(M_PLAYBACK);
    }
}

int main(int argc, char **argv, KernelAPI *api)
{
    unsigned seconds = 30;
    if (argc < 2 || argc > 3 || !argv[1][0]) goto usage;
    if (argc == 3) {
        seconds = 0;
        for (const char *p = argv[2]; *p; ++p) {
            if (*p < '0' || *p > '9') goto usage;
            seconds = seconds * 10 + (*p - '0');
            if (seconds > 120) goto usage;
        }
        if (!seconds) goto usage;
    }

    u32 adapter, gen;
    int rc = api->gfx2_display_enter(GFX2_ENTER_BUILTIN, &adapter, &gen);
    if (!rc) {
        rc = api->osri_show(argv[1], seconds * 1000);
        (void)api->gfx2_display_leave(adapter);
    }
    if (api->sys_isatty(rc < 0 ? 2 : 1)) os32_msg_bind("app:osriview", api->mem_alloc, MSG_OSRIVIEW_BUF_BYTES);
    fprintf(rc < 0 ? stderr : stdout, "osriview: %s\n", result_message(rc));
    return rc < 0;

usage:
    fprintf(stderr, "usage: osriview path [seconds]\n");
    return 1;
}
