#define main guiprob_main
#include "userland/ppc/guiprob.c"
#undef main

static int waited, polled, painted, commits, invalid;
static int __cdecl input(IN2_Event *event, u32 cap)
{
    (void)cap;
    if (waited < 3) return 0;
    event->type = IN2_EV_KEY;
    event->dev = 1;
    event->u.key.sc = 0x1d;
    event->u.key.down = 1;
    return 1;
}

int os32gui_wait(u32 timeout_ticks)
{
    (void)timeout_ticks;
    if (++waited > 6) return -1;
    return 0;
}

int os32gui_poll(GuiEvent *out, u32 cap, u16 *dropped, u8 *overflow)
{
    (void)dropped;
    (void)overflow;
    static const GuiEvent ring[] = {
        {.kind = GUI_EV_PAINT, .window = 1, .payload.rect = {0, 0, 10, 10}},
        {.kind = GUI_EV_PAINT, .window = 2, .payload.rect = {0, 0, 10, 10}},
        {.kind = GUI_EV_KEY, .sub = 1, .window = 2, .payload.key.scan = 0x1d},
        {.kind = GUI_EV_KEY, .sub = 0, .window = 2, .payload.key.scan = 0x1d},
    };
    u32 n = 0;
    while (n < cap && polled < 4) out[n++] = ring[polled++];
    return (int)n;
}

u32 os32gui_window_surface(u32 window)
{
    return window;
}

void os32gui_fill_rect(u32 surface, GuiRect16 rect, u32 style)
{
    if (surface != painted + 1 || rect.w != 10) invalid = 1;
    (void)style;
    painted++;
}

int os32gui_commit(u32 window)
{
    commits++;
    if (window || painted != 2) invalid = 1;
    return 0;
}

static u32 diag_tick(void) { return 0; }

int probe(void)
{
    static KernelAPI model = {.get_tick = diag_tick, .in2_read = input};
    api = &model;
    if (!next_input(2, IN2_EV_KEY, 1, 0x1d, 1)) return 128;
    if (!polled) return 1;
    if (invalid || painted != 2 || commits != 1) return 2;
    if (!wm_event(GUI_EV_KEY, 1, 2) || !wm_event(GUI_EV_KEY, 0, 2)) return 3;
    return 0;
}
