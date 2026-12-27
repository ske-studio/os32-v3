#ifndef OS32_SHELL_EXTENT_H
#define OS32_SHELL_EXTENT_H
#include "types.h"

struct shell_extent { u32 shift, base, heap_size; };

int shell_extent_layout(u32 text, u32 bss, u32 heap, struct shell_extent *out);
int shell_extent_claim(u32 shift);
void shell_extent_release(void);
#endif
