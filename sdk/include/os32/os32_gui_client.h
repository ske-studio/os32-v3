#ifndef OS32_GUI_CLIENT_H
#define OS32_GUI_CLIENT_H

#include "os32api.h"
#include "os32_gui_shared.h"

/* Static C entry points into libos32gui (shlib.rs). */
int os32gui_shlib_init(KernelAPI *api);
int os32gui_client_init(void);
int os32gui_poll(GuiEvent *out, u32 cap, u16 *dropped, u8 *overflow);
int os32gui_wait(u32 timeout_ticks);
int os32gui_commit(u32 window);
int os32gui_win_create(const GuiWinSpec *spec, u32 *out);
int os32gui_win_destroy(u32 window);
int os32gui_win_client_rect(u32 window, GuiRect16 *out);
u32 os32gui_create_window_surface(GuiRect16 rect);
u32 os32gui_window_surface(u32 window);
int os32gui_surface_copy_sid(u32 surface, int x, int y, unsigned long sid);
void os32gui_fill_rect(u32 surface, GuiRect16 rect, u32 style);

#endif
