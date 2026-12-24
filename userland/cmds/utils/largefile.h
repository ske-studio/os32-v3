#include <fcntl.h>
#undef st_atime
#undef st_mtime
#undef st_ctime
#include "os32_kapi_shared.h"
#include "userland/lib/rt/decimal64.h"

int os32_crt_open_flags = KAPI_O_LARGEFILE;
