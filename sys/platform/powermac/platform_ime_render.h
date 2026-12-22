/* Build-selected private default renderer. */
#ifndef OS32_IME_DEFAULT_RENDER_H
#define OS32_IME_DEFAULT_RENDER_H
#include "sys/kern/ime/ime_render.h"
extern const IME_Render pm_ime_render;
#define IME_DEFAULT_RENDER (&pm_ime_render)
#endif
