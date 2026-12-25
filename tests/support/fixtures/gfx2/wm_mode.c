#include "bootjson.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

extern int bootjson_mode(const char *, unsigned, unsigned *, unsigned *, unsigned *, unsigned *);

int warnings;
void mode_message(unsigned char attr, const unsigned char *fmt, ...)
{
    char line[160];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, (const char *)fmt, args);
    va_end(args);
    if (warnings == 0 && !strcmp(line, "GFXMODE 800x600-16bpp@60: not in the mode list of this device and monitor, using the default\n"))
        warnings++;
    else if (warnings == 1 && !strcmp(line, "GFXMODE 800x600-16bpp@60: cannot set mode (rc=-1), using the default\n"))
        warnings++;
    else
        warnings = -100;
}
