#ifndef PLATFORM_BOOTGFX_H
#define PLATFORM_BOOTGFX_H

struct bootgfx_option { const char *value; unsigned long note_id; const char *note; };
static const struct bootgfx_option bootgfx_options[] = {
    {"auto", 0, 0}, {"of_fb", 0, 0}, {"rage128", 0, 0}, {"geforce", 0, 0}, {0, 0, 0}
};
#define BOOTGFX_REASON 0, ""

#endif
