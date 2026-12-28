#ifndef PLATFORM_BOOTGFX_H
#define PLATFORM_BOOTGFX_H

struct bootgfx_option { const char *value; unsigned long note_id; const char *note; };
static const struct bootgfx_option bootgfx_options[] = {
    {"auto", 0, 0}, {"pc98", 0, 0}, {"pegc", 0, 0}, {"cirrus", 0, 0},
    {"geforce", 0, 0}, {"trident", 0, 0}, {"hal_emu", 0, 0}, {0, 0, 0}
};
#define BOOTGFX_REASON 0, ""

#endif
