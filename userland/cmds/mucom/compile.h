#ifndef MUCOM_COMPILE_H
#define MUCOM_COMPILE_H

#include "../../../lib/mucom88/mucom.h"

/* Command layer only. A NULL voice_file omits -v, an empty value names voice.dat. */
int32_t mucom_compile_with_voice(const uint8_t *src, uint32_t len, uint8_t *out,
                                 uint32_t cap, mucom_diag diag, const char *voice_file);
int32_t mucom_compile_input(const uint8_t *src, uint32_t len, uint8_t *out,
                            uint32_t cap, mucom_diag diag);

/* Compile to one MUB8 in out. Resolve tag filenames relative to the current song directory.
 * Caller supplies disjoint tag scratch and output. */
int32_t mucom_compile_mub(const uint8_t *src, uint32_t len, const char *voice_file,
                          uint8_t *tags, uint32_t tag_cap,
                          uint8_t *out, uint32_t cap, mucom_diag diag);
const char *mucom_stdout(unsigned long id, const char *en);
const char *mucom_stderr(unsigned long id, const char *en);
#endif
