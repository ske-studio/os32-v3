#ifndef GF_FOUNDATION_CONTRACT_H
#define GF_FOUNDATION_CONTRACT_H
/* C89 request shared with the shell; kernel owner types stay private. */
#include "types.h"

#define GF_OP_FOUNDATION 16U
enum gf1_case { GF1_STATUS, GF1_INSTMEM, GF1_VBLANK, GF1_CYCLE };
struct gf1_request { u32 size, test, session; int rc; };
#endif
