#ifndef V86_MOUSE_H
#define V86_MOUSE_H
#include "types.h"

void v86_mouse_reset(void);
void v86_mouse_move(i16 dx, i16 dy);
void v86_mouse_buttons(u8 mask);
void v86_mouse_tick(void);
int v86_mouse_is_port(u16 port);
u8 v86_mouse_in(u16 port);
void v86_mouse_out(u16 port, u8 value);
#endif
