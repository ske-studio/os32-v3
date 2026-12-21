#ifndef PLATFORM_BOOTGFX_H
#define PLATFORM_BOOTGFX_H

struct bootgfx_option { const char *value, *note; };
static const struct bootgfx_option bootgfx_options[] = { {0, 0} };
#define BOOTGFX_REASON "この環境では GFX は表示装置の選択に使われません"

#endif
