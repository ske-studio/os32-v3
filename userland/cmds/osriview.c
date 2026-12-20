#include "os32api.h"
#include <stdio.h>

static const char *result_message(int rc)
{
    switch (rc) {
    case 0:                 return "finished";
    case 1:                 return "cancelled";
    case OS32_ERR_INVAL:    return "invalid path or image";
    case OS32_ERR_NOTFOUND: return "file not found";
    case OS32_ERR_IO:       return "I/O error";
    case OS32_ERR_NOSPC:    return "insufficient resources";
    case OS32_ERR_NOSYS:    return "display unsupported";
    case OS32_ERR_BUSY:     return "display busy";
    case OS32_ERR_AGAIN:    return "try again";
    default:                return "playback failed";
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
    fprintf(rc < 0 ? stderr : stdout, "osriview: %s\n", result_message(rc));
    return rc < 0;

usage:
    fprintf(stderr, "usage: osriview path [seconds]\n");
    return 1;
}
