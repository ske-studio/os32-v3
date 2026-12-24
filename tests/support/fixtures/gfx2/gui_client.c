#include "os32_gui_shared.h"
#include "os32api.h"
#include "../fail.h"

/* 静的 client のために CRT の KAPI ポインタを用意する。 */
KernelAPI *kapi;

extern int os32gui_poll(GuiEvent *, unsigned, unsigned short *, unsigned char *);
extern int os32gui_win_resize(unsigned, int, int);

int poll_from_c(GuiEvent *events, unsigned cap)
{
    return os32gui_poll(events, cap, 0, 0);
}

int resize_from_c(unsigned window)
{
    return os32gui_win_resize(window, 92, 72);
}

void quiet_print(unsigned char attr, const unsigned char *fmt, ...)
{
    (void)attr;
    (void)fmt;
}

void configure_move_ok(int ok)
{
    FAIL_IF(!ok, "same size configure called app");
}

void configure_resize_ok(int ok)
{
    FAIL_IF(!ok, "resize configure must call app once");
}
