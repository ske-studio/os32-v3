/* Supply sorted LE pairs directly at the file boundary. A nonzero mapping
 * for U+0000 makes narrowing U+10000 to a 16-bit lookup observable. */
#include "sys/kern/console/unicode_file.c"
#include "../fm_control/check.h"

static u8 pairs[UNICODE_FILE_BYTES];

int main(void)
{
    for (u32 i = 0; i < UNICODE_FILE_PAIRS; i++) {
        u8 *pair = pairs + i * UNICODE_FILE_PAIR_BYTES;
        pair[0] = (u8)i;
        pair[1] = (u8)(i >> 8);
        pair[2] = 0x21;
        pair[3] = 0x30;
    }
    unicode_pairs = pairs;
    check(unicode_file_lookup(0x3041) == 0x2421 && unicode_file_lookup(0x3093) == 0x2473 &&
          unicode_file_lookup(0x30a1) == 0x2521 && unicode_file_lookup(0x30f6) == 0x2576,
          "unicode:kana endpoints");
    check(unicode_file_lookup(0) == 0x3021 && unicode_file_lookup(0xffff) == 0 &&
          unicode_file_lookup(0x10000) == 0, "unicode:BMP limit");
    return 0;
}
