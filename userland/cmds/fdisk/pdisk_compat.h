#include <stdio.h>
#include <string.h>
#include <strings.h>
#define printf(...) ((void)0)
size_t pdisk_copy(char *, const char *, size_t);
#define strlcpy pdisk_copy
