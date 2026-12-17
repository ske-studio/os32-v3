#ifndef GFX_OSRI_KEY_H
#define GFX_OSRI_KEY_H
#include "input_service.h"
#include "kbd.h"
#define OSRI_ESC_ASCII 0x1b

/* -1 empty, 0 Esc, 1 key press, 2 release (consume without extending). */
static inline int gfx_osri_key(int gui, int peek)
{
    if (gui) {
        int raw = input_trygetrawkey();
        if (raw < 0) return -1;
        if (!(raw & KBD_RAW_MAKE)) return 2;
        return (raw & KBD_RAW_KEY_MAKE_MASK) != (KEY_ESC | KBD_RAW_MAKE);
    }
    if (peek && input_peekkey() < 0) return -1;
    int key = input_trygetkey();
    return key < 0 ? -1 : (key & 0xff) != OSRI_ESC_ASCII;
}
#endif
