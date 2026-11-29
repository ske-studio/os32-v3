#ifndef MUCOM_COMPILE_H
#define MUCOM_COMPILE_H

#include "../../../lib/mucom88/mucom.h"

/* Command layer only. A NULL voice_file omits -v, an empty value names voice.dat. */
int32_t mucom_compile_with_voice(const uint8_t *src, uint32_t len, uint8_t *out,
                                 uint32_t cap, mucom_diag diag, const char *voice_file);
int32_t mucom_compile_input(const uint8_t *src, uint32_t len, uint8_t *out,
                            uint32_t cap, mucom_diag diag);

#endif
