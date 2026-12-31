#ifndef GFX2_FIXTURE_MPEG_BLOCK_INPUT_H
#define GFX2_FIXTURE_MPEG_BLOCK_INPUT_H

#include "os32_gfx2_mpeg.h"

_Static_assert(sizeof(GFX2_MpegHead) == 248, "MPEG head size");
_Static_assert(sizeof(GFX2_MpegItem) == 36, "MPEG item size");
_Static_assert(sizeof(GFX2_MpegRun) == 136, "MPEG run size");

#endif
