#ifndef PLATFORM_BOOTGFX_H
#define PLATFORM_BOOTGFX_H

struct bootgfx_option { const char *value, *note; };
static const struct bootgfx_option bootgfx_options[] = {
    {"auto", 0}, {"pc98", 0}, {"pegc", 0}, {"cirrus", 0},
    {"geforce", "GFX が geforce でも GUI が 1 なら自動起動時は pc98"}, {"trident", 0}, {0, 0}
};
#define BOOTGFX_REASON ""

#endif
