#include "fail.h"
#include "memmap.h"

extern const u8 file[], file_end[], expected[], expected_end[];
extern u32 load_original(const u8 *, const u8 *, int, u8 *);
static u8 original[MEM_SHLIB_SIZE];

int probe(void)
{
    u32 size = load_original(file, file_end, SOUND, original);
    FAIL_IF(size != expected_end - expected, "original size");
    for (u32 i = 0; i < size; i++)
        FAIL_IF(original[i] != expected[i], "original bytes");
    return 0;
}
