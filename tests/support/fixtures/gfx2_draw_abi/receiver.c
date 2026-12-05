#include "shell_service.h"
#include "os32_gfx2_draw.h"


#define FIELD(T, f, off) _Static_assert(__builtin_offsetof(T, f) == off, #T "." #f)
_Static_assert(sizeof(GFX2_Op) == 80, "GFX2_Op");
_Static_assert(sizeof(GXRect) == 16, "GXRect");
FIELD(GXRect, x, 0);
FIELD(GXRect, y, 4);
FIELD(GXRect, w, 8);
FIELD(GXRect, h, 12);
_Static_assert(sizeof(GXColor) == 8, "GXColor");
FIELD(GXColor, kind, 0);
FIELD(GXColor, value, 4);
_Static_assert(sizeof(GFX2_ExtHeader) == 8, "GFX2_ExtHeader");
FIELD(GFX2_ExtHeader, code, 0);
FIELD(GFX2_ExtHeader, bytes, 4);
_Static_assert(sizeof(GFX2_ExtCaps) == 16, "GFX2_ExtCaps");
FIELD(GFX2_ExtCaps, hw, 0);
FIELD(GFX2_ExtCaps, now_hw, 4);
FIELD(GFX2_ExtCaps, now_sw, 8);
FIELD(GFX2_ExtCaps, exact, 12);
_Static_assert(sizeof(GFX2_SessionInfo) == 32, "GFX2_SessionInfo");
FIELD(GFX2_SessionInfo, owner_app, 0);
FIELD(GFX2_SessionInfo, adapter_gen, 4);
FIELD(GFX2_SessionInfo, display_fmt, 8);
FIELD(GFX2_SessionInfo, transfer_fmt, 12);
FIELD(GFX2_SessionInfo, colors, 16);
FIELD(GFX2_SessionInfo, lease_mask, 20);
FIELD(GFX2_SessionInfo, lease_first, 24);
FIELD(GFX2_SessionInfo, lease_count, 28);
_Static_assert(sizeof(WmGfx) == 144, "WmGfx");
_Static_assert(__builtin_offsetof(WmGfx, handoff_arm) == 136, "handoff_arm");
_Static_assert(__builtin_offsetof(WmGfx, head_info) == 140, "head_info");
FIELD(WmGfx, version, 0);
FIELD(WmGfx, size, 4);
FIELD(WmGfx, display_enter, 8);
FIELD(WmGfx, display_leave, 12);
FIELD(WmGfx, adapter_gen, 16);
FIELD(WmGfx, caps, 20);
FIELD(WmGfx, session_info, 24);
FIELD(WmGfx, mode_count, 28);
FIELD(WmGfx, mode_get, 32);
FIELD(WmGfx, mode_set, 36);
FIELD(WmGfx, screen_surface, 40);
FIELD(WmGfx, surface_create, 44);
FIELD(WmGfx, surface_desc, 48);
FIELD(WmGfx, surface_free, 52);
FIELD(WmGfx, lock, 56);
FIELD(WmGfx, unlock, 60);
FIELD(WmGfx, check_op, 64);
FIELD(WmGfx, check_actual, 68);
FIELD(WmGfx, submit, 72);
FIELD(WmGfx, fence_wait, 76);
FIELD(WmGfx, fence_query, 80);
FIELD(WmGfx, palette_get, 84);
FIELD(WmGfx, palette, 88);
FIELD(WmGfx, present, 92);
FIELD(WmGfx, present_draw, 96);
FIELD(WmGfx, extended, 100);
FIELD(WmGfx, ext_caps, 104);
FIELD(WmGfx, cursor_image, 108);
FIELD(WmGfx, cursor_move, 112);
FIELD(WmGfx, cursor_show, 116);
FIELD(WmGfx, bind_window, 120);
FIELD(WmGfx, copy_window, 124);
FIELD(WmGfx, unbind_window, 128);
FIELD(WmGfx, palette_replace, 132);

extern int rust_copy(u32, GXRect, int, int);
extern int rust_fill(GXSurface *, GXRect, GXColor);
extern int rust_call(const WmGfx *);

static int rect_ok(GXRect r)
{
    return r.x == -17 && r.y == 23 && r.w == 31 && r.h == 47;
}

int c_copy(u32 window, GXRect r, int dx, int dy)
{
    return window == 59 && rect_ok(r) && dx == -67 && dy == 73 ? -11 : 1;
}

int gfx2_draw_fill(GXSurface *d, GXRect r, GXColor c)
{
    return !d && rect_ok(r) && c.kind == 1 && c.value == 0xf1234567u ? -17 : 2;
}

int probe(void)
{
    static const WmGfx from_c = { .version = 1, .size = sizeof(WmGfx), .copy_window = c_copy };
    static const WmGfx from_rust = { .version = 1, .size = sizeof(WmGfx), .copy_window = rust_copy };
    GXRect r = {.x = -17, .y = 23, .w = 31, .h = 47};
    GXColor c = {1, 0xf1234567u};
    if (from_rust.copy_window(59, r, -67, 73) != -11) return 1;
    if (rust_fill(0, r, c) != -17) return 2;
    return rust_call(&from_c);
}
