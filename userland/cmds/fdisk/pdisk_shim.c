#include "io.h"
#include <string.h>

int lflag = 1;
int get_okay(const char *prompt, int def) { return 0; }
void my_ungetch(int c) {}
void flush_to_newline(int c) {}

size_t pdisk_copy(char *dst, const char *src, size_t size)
{
    size_t len = strlen(src);
    size_t n = len < size ? len : size - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
    return len;
}
