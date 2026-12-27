#ifndef OS32_PC98_GFX_CONFIG_H
#define OS32_PC98_GFX_CONFIG_H

#include "pgalloc.h"

/* The config reader supplies GUI's existing default (0). */
static inline int gfx_geforce_pref(int gui)
{ return gui == 1 ? LEDGER_SF_PC98 : LEDGER_SF_GEFORCE; }

/* Cirrus の実 probe が graphics 境界で試行済みか (成功・失敗とも記録)。 */
int gfx_cirrus_probed(void);

#endif
