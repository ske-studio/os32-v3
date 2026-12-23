#ifndef PLATFORM_BOOTGFX_H
#define PLATFORM_BOOTGFX_H

struct bootgfx_option { const char *value; unsigned long note_id; const char *note; };
static const struct bootgfx_option bootgfx_options[] = { {0, 0, 0} };
#define BOOTGFX_REASON M_GFX_UNUSED

#endif
