#ifndef VER_BACKEND_CONTRACT_H
#define VER_BACKEND_CONTRACT_H

#include "ver_info.h"

#define VER_DEVICE (OS32_VER_DEVICE | OS32_VER_INDENT)

typedef struct {
    OS32_VerLine *line;
    const char *label;
    u32 used;
    int overflow;
} VerLineBuilder;

VerLineBuilder ver_line(OS32_VerInfo *out, u32 kind, const char *label);
void ver_text(VerLineBuilder *b, const char *text);
void ver_number(VerLineBuilder *b, u32 value, int hex_digits);
void ver_end(VerLineBuilder *b);
void ver_media(const VerSnapshot *s, OS32_VerInfo *out, const char *prefix);
void ver_display(const VerSnapshot *s, OS32_VerInfo *out);

struct ver_backend {
    const char *head;
    void (*collect)(VerSnapshot *s);
    void (*devices)(const VerSnapshot *s, OS32_VerInfo *out);
};

extern const struct ver_backend platform_ver_backend;

#endif
