#ifndef KDEBUG_KPEEK_H
#define KDEBUG_KPEEK_H
#include "types.h"
#include "os32_kapi_shared.h"

void kpeek_load(u32 addr, u32 width, u32 len, u8 *out);
/* kdebug ops slot 18 (dbg_call) */
i32 kpeek_call(u32 op, void *buf, u32 size);
#endif
