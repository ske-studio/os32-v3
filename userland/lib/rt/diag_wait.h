#ifndef OS32_DIAG_WAIT_H
#define OS32_DIAG_WAIT_H

#include "os32api.h"
#include "os32_gfx2_draw.h"

static inline int diag_index8(GX *g)
{
    int w, h;
    unsigned long colors;
    int rc = gfx2_draw_screen_info(g, &w, &h, &colors);
    if (rc || colors) return rc;
    GFX2_ModeWant want = {.w=w, .h=h, .bpp=8};
    GFX2_ModeInfo m;
    rc = gfx2_draw_mode_pick(g, &want, &m);
    return rc ? rc : gfx2_draw_mode(g, m.id);
}

enum { DIAG_SECONDS = 60, DIAG_PROBE_SECONDS = 120 };

static inline int diag_decimal(const char *s, int max)
{
    int value = 0;
    if (!*s) return -1;
    while (*s) {
        if (*s < '0' || *s > '9') return -1;
        int digit = *s++ - '0';
        if (value > max / 10 || (value == max / 10 && digit > max % 10)) return -1;
        value = value * 10 + digit;
    }
    return value;
}

enum diag_args { DIAG_NONE, DIAG_POSITIONAL, DIAG_MODES };

static inline int diag_option(KernelAPI *api, int *argc, char **argv, int fallback,
                              enum diag_args args)
{
    if (*argc <= 1) return fallback;
    const char *value = 0;
    for (int i = 1; i < *argc; ++i) {
        const char *p = argv[i];
        if (p[0] == '-' && p[1] == 't' && !p[2]) {
            if (i != *argc - 2) goto usage;
            *argc = i;
            value = argv[i + 1];
            break;
        }
        if (args == DIAG_POSITIONAL && *argc == 2) {
            value = p;
            break;
        }
        if (args != DIAG_MODES) goto usage;
    }
    if (!value) return fallback;
    int seconds = diag_decimal(value, 0xffffffffu / OS32_TICK_HZ);
    if (seconds > 0) return seconds;
usage:
    api->kprintf(ATTR_WHITE, "Usage: %s%s [-t seconds]\n", argv[0],
                 args == DIAG_MODES ? " [mode ...]" : "");
    return -1;
}

static inline int diag_idle(KernelAPI *api, u32 *last, u32 now, int seconds, int active)
{
    if (active) *last = now;
    if (now - *last < (u32)seconds * OS32_TICK_HZ) return 0;
    if (api->console_get_cursor_x()) api->kprintf(ATTR_WHITE, "\n");
    api->kprintf(ATTR_WHITE, "Input timeout.\n");
    return 1;
}

static inline int diag_expired(KernelAPI *api, u32 start, int seconds)
{
    return diag_idle(api, &start, api->get_tick(), seconds, 0);
}

/* A fresh interval for each stage and each real key, including skipped keys. */
static inline int diag_wait(KernelAPI *api, int seconds, int (__cdecl *read_key)(void), int wanted)
{
    u32 last = api->get_tick();
    for (;;) {
        int key = read_key();
        if (key >= 0 && (wanted < 0 || (key & 255) == wanted)) return key;
        if (diag_idle(api, &last, api->get_tick(), seconds, key >= 0)) return -1;
        api->sys_yield();
    }
}

static inline int diag_wait_key(KernelAPI *api, int seconds)
{
    return diag_wait(api, seconds, api->kbd_trygetkey, -1);
}

#endif
