#include "shell_service.h"
#include "os32_gfx2_ext2d.h"
#include "os32_gfx2_video.h"
#include "os32_gfx2_mpeg.h"


#define FIELD(T, f, off) _Static_assert(__builtin_offsetof(T, f) == off, #T "." #f)
_Static_assert(__builtin_types_compatible_p(__typeof__(&gfx2_draw_screen_info),
               int (*)(GX *, int *, int *, unsigned long *)), "screen info signature");
_Static_assert(__builtin_types_compatible_p(__typeof__(&gfx2_mpeg_items),
               int (*)(GX *, const GFX2_MpegHead *, const GFX2_MpegItem *,
                       unsigned long, const unsigned long *)), "gfx2_mpeg_items");
_Static_assert(sizeof(GFX2_MpegTap) == 6, "GFX2_MpegTap");
FIELD(GFX2_MpegTap, ref, 0);
FIELD(GFX2_MpegTap, parity, 1);
FIELD(GFX2_MpegTap, dx, 2);
FIELD(GFX2_MpegTap, dy, 4);
_Static_assert(sizeof(GFX2_MpegHead) == 244, "GFX2_MpegHead");
FIELD(GFX2_MpegHead, dst, 0);
FIELD(GFX2_MpegHead, src, 36);
FIELD(GFX2_MpegHead, picture, 108);
FIELD(GFX2_MpegHead, matrix, 112);
FIELD(GFX2_MpegHead, dc_precision, 240);
_Static_assert(sizeof(GFX2_MpegItem) == 36, "GFX2_MpegItem");
FIELD(GFX2_MpegItem, mbx, 0);
FIELD(GFX2_MpegItem, mby, 1);
FIELD(GFX2_MpegItem, dct, 2);
FIELD(GFX2_MpegItem, pred, 3);
FIELD(GFX2_MpegItem, scale, 4);
FIELD(GFX2_MpegItem, cbp, 5);
FIELD(GFX2_MpegItem, n, 6);
FIELD(GFX2_MpegItem, tap, 12);
_Static_assert(sizeof(GFX2_MpegRun) == 136, "GFX2_MpegRun");
FIELD(GFX2_MpegRun, h, 0);
FIELD(GFX2_MpegRun, dst, 8);
FIELD(GFX2_MpegRun, src, 44);
FIELD(GFX2_MpegRun, picture, 116);
FIELD(GFX2_MpegRun, count, 120);
FIELD(GFX2_MpegRun, data, 124);
FIELD(GFX2_MpegRun, words, 132);
_Static_assert(GFX2_MPEG_PICTURE_FRAME == 0, "GFX2_MPEG_PICTURE_FRAME");
_Static_assert(GFX2_MPEG_PICTURE_TOP == 1, "GFX2_MPEG_PICTURE_TOP");
_Static_assert(GFX2_MPEG_PICTURE_BOTTOM == 2, "GFX2_MPEG_PICTURE_BOTTOM");
_Static_assert(GFX2_MPEG_DCT_FRAME == 0, "GFX2_MPEG_DCT_FRAME");
_Static_assert(GFX2_MPEG_DCT_FIELD == 1, "GFX2_MPEG_DCT_FIELD");
_Static_assert(GFX2_MPEG_PRED_INTRA == 0, "GFX2_MPEG_PRED_INTRA");
_Static_assert(GFX2_MPEG_PRED_FRAME == 1, "GFX2_MPEG_PRED_FRAME");
_Static_assert(GFX2_MPEG_PRED_FIELD == 2, "GFX2_MPEG_PRED_FIELD");
_Static_assert(GFX2_MPEG_PRED_SPLIT16X8 == 3, "GFX2_MPEG_PRED_SPLIT16X8");
_Static_assert(GFX2_MPEG_PRED_DUAL_PRIME == 4, "GFX2_MPEG_PRED_DUAL_PRIME");

_Static_assert(sizeof(GFX2_VideoRef) == 8, "GFX2_VideoRef");
FIELD(GFX2_VideoRef, sid, 0);
FIELD(GFX2_VideoRef, gen, 4);
_Static_assert(sizeof(GFX2_VideoFrame) == 36, "GFX2_VideoFrame");
FIELD(GFX2_VideoFrame, fmt, 0);
FIELD(GFX2_VideoFrame, w, 4);
FIELD(GFX2_VideoFrame, h, 8);
FIELD(GFX2_VideoFrame, p, 12);
_Static_assert(sizeof(GFX2_VideoInput) == 16, "GFX2_VideoInput");
FIELD(GFX2_VideoInput, base, 0);
FIELD(GFX2_VideoInput, offset, 4);
FIELD(GFX2_VideoInput, pitch, 8);
FIELD(GFX2_VideoInput, bytes, 12);
_Static_assert(sizeof(GFX2_VideoUpload) == 96, "GFX2_VideoUpload");
FIELD(GFX2_VideoUpload, h, 0);
FIELD(GFX2_VideoUpload, check, 8);
FIELD(GFX2_VideoUpload, f, 12);
FIELD(GFX2_VideoUpload, in, 48);
_Static_assert(sizeof(GFX2_VideoBlit) == 148, "GFX2_VideoBlit");
FIELD(GFX2_VideoBlit, h, 0);
FIELD(GFX2_VideoBlit, check, 8);
FIELD(GFX2_VideoBlit, f, 12);
FIELD(GFX2_VideoBlit, dst, 48);
FIELD(GFX2_VideoBlit, src, 56);
FIELD(GFX2_VideoBlit, target, 72);
FIELD(GFX2_VideoBlit, op, 88);
FIELD(GFX2_VideoBlit, filter, 92);
FIELD(GFX2_VideoBlit, correct, 96);
FIELD(GFX2_VideoBlit, matrix, 100);
_Static_assert(sizeof(GFX2_VideoOverlaySet) == 96, "GFX2_VideoOverlaySet");
FIELD(GFX2_VideoOverlaySet, h, 0);
FIELD(GFX2_VideoOverlaySet, check, 8);
FIELD(GFX2_VideoOverlaySet, f, 12);
FIELD(GFX2_VideoOverlaySet, head, 48);
FIELD(GFX2_VideoOverlaySet, src, 52);
FIELD(GFX2_VideoOverlaySet, target, 68);
FIELD(GFX2_VideoOverlaySet, filter, 84);
_Static_assert(sizeof(GFX2_VideoOverlayOff) == 16, "GFX2_VideoOverlayOff");
FIELD(GFX2_VideoOverlayOff, h, 0);
FIELD(GFX2_VideoOverlayOff, check, 8);
FIELD(GFX2_VideoOverlayOff, head, 12);
_Static_assert(sizeof(GFX2_VideoAllocation) == 44, "GFX2_VideoAllocation");
FIELD(GFX2_VideoAllocation, a, 0);
FIELD(GFX2_VideoAllocation, ag, 4);
FIELD(GFX2_VideoAllocation, frame, 8);
_Static_assert(sizeof(GFX2_VideoBlitArgs) == 132, "GFX2_VideoBlitArgs");
FIELD(GFX2_VideoBlitArgs, check, 0);
FIELD(GFX2_VideoBlitArgs, f, 4);
FIELD(GFX2_VideoBlitArgs, src, 40);
FIELD(GFX2_VideoBlitArgs, target, 56);
FIELD(GFX2_VideoBlitArgs, op, 72);
FIELD(GFX2_VideoBlitArgs, filter, 76);
FIELD(GFX2_VideoBlitArgs, correct, 80);
FIELD(GFX2_VideoBlitArgs, matrix, 84);
_Static_assert(sizeof(GFX2_MaskedRop) == 92, "GFX2_MaskedRop");
FIELD(GFX2_MaskedRop, h, 0);
FIELD(GFX2_MaskedRop, op, 8);
FIELD(GFX2_MaskedRop, planemask, 88);
_Static_assert(sizeof(GFX2_Composite) == 68, "GFX2_Composite");
FIELD(GFX2_Composite, h, 0);
FIELD(GFX2_Composite, dst, 8);
FIELD(GFX2_Composite, src, 12);
FIELD(GFX2_Composite, mask, 16);
FIELD(GFX2_Composite, rule, 20);
FIELD(GFX2_Composite, src_kind, 24);
FIELD(GFX2_Composite, mask_kind, 28);
FIELD(GFX2_Composite, solid, 32);
FIELD(GFX2_Composite, dx, 36);
FIELD(GFX2_Composite, dy, 40);
FIELD(GFX2_Composite, sx, 44);
FIELD(GFX2_Composite, sy, 48);
FIELD(GFX2_Composite, mx, 52);
FIELD(GFX2_Composite, my, 56);
FIELD(GFX2_Composite, w, 60);
FIELD(GFX2_Composite, hgt, 64);
_Static_assert(GFX2_EXT_MASKED_ROP == 1, "GFX2_EXT_MASKED_ROP");
_Static_assert(GFX2_EXT_COMPOSITE == 2, "GFX2_EXT_COMPOSITE");
_Static_assert(GFX2_RULE_CLEAR == 0, "GFX2_RULE_CLEAR");
_Static_assert(GFX2_RULE_SRC == 1, "GFX2_RULE_SRC");
_Static_assert(GFX2_RULE_DST == 2, "GFX2_RULE_DST");
_Static_assert(GFX2_RULE_OVER == 3, "GFX2_RULE_OVER");
_Static_assert(GFX2_RULE_OVER_REVERSE == 4, "GFX2_RULE_OVER_REVERSE");
_Static_assert(GFX2_RULE_IN == 5, "GFX2_RULE_IN");
_Static_assert(GFX2_RULE_IN_REVERSE == 6, "GFX2_RULE_IN_REVERSE");
_Static_assert(GFX2_RULE_OUT == 7, "GFX2_RULE_OUT");
_Static_assert(GFX2_RULE_OUT_REVERSE == 8, "GFX2_RULE_OUT_REVERSE");
_Static_assert(GFX2_RULE_ATOP == 9, "GFX2_RULE_ATOP");
_Static_assert(GFX2_RULE_ATOP_REVERSE == 10, "GFX2_RULE_ATOP_REVERSE");
_Static_assert(GFX2_RULE_XOR == 11, "GFX2_RULE_XOR");
_Static_assert(GFX2_RULE_ADD == 12, "GFX2_RULE_ADD");
_Static_assert(GFX2_SRC_SURFACE == 0, "GFX2_SRC_SURFACE");
_Static_assert(GFX2_SRC_SOLID == 1, "GFX2_SRC_SOLID");
_Static_assert(GFX2_MASK_NONE == 0, "GFX2_MASK_NONE");
_Static_assert(GFX2_MASK_A8 == 1, "GFX2_MASK_A8");
_Static_assert(GFX2_MASK_COMPONENT == 2, "GFX2_MASK_COMPONENT");
_Static_assert(__builtin_types_compatible_p(__typeof__(&gfx2_draw_extended),
               int (*)(GX *, GXSurface *, GXSurface *, GXSurface *, const GFX2_ExtHeader *)),
               "gfx2_draw_extended signature");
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
extern int rust_extended(const GFX2_ExtHeader *);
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

static const GFX2_Composite composite = { .h = {GFX2_EXT_COMPOSITE, sizeof(GFX2_Composite)} };

int gfx2_draw_extended(GX *g, GXSurface *dst, GXSurface *src,
                       GXSurface *aux, const GFX2_ExtHeader *cmd)
{
    if (g == (GX *)0x2200 && !dst && !src && !aux && cmd &&
        cmd->code == GFX2_EXT_OVERLAY_SET && cmd->bytes == sizeof(GFX2_VideoOverlaySet) &&
        ((const GFX2_VideoOverlaySet *)cmd)->check == 1) return -38;
    return g == (GX *)0x1100 && dst == (GXSurface *)0x2200 &&
           src == (GXSurface *)0x3300 && aux == (GXSurface *)0x4400 &&
           cmd == &composite.h ? -29 : 3;
}

int gfx2_draw_cursor_image(GX *g, u32 head, const GXSurface *image)
{
    return g == (GX *)0x2200 && head == 3 && image == (GXSurface *)0x6600 ? -35 : 3;
}

int gfx2_draw_cursor_move(GX *g, u32 head, int x, int y)
{
    return g == (GX *)0x2200 && head == 3 && x == -7 && y == 9 ? -36 : 3;
}

int gfx2_draw_cursor_show(GX *g, u32 head, u32 show)
{
    return g == (GX *)0x2200 && head == 3 && show == 1 ? -37 : 3;
}

extern int rust_video(void);

int gfx2_video_create(u32 a, u32 ag, u32 fmt, u32 w, u32 h, u32 pool, GFX2_VideoAllocation *out)
{
    return a == 7 && ag == 11 && fmt == 3 && w == 5 && h == 9 && pool == 3 &&
           out == (GFX2_VideoAllocation *)0x1100 ? -31 : 1;
}

int gfx2_video_free(u32 a, u32 ag, GFX2_VideoAllocation *out)
{
    return a == 7 && ag == 11 && out == (GFX2_VideoAllocation *)0x1100 ? -32 : 1;
}

int gfx2_video_upload(GX *g, const GFX2_VideoUpload *cmd)
{
    return g == (GX *)0x2200 && cmd == (const GFX2_VideoUpload *)0x3300 ? -33 : 1;
}

int gfx2_video_blit(GX *g, GXSurface *dst, const GFX2_VideoBlitArgs *args)
{
    return g == (GX *)0x2200 && dst == (GXSurface *)0x4400 &&
           args == (const GFX2_VideoBlitArgs *)0x5500 ? -34 : 1;
}

#ifdef MPEG_CORE_PROBE
#include "userland/lib/gfx/v2/mpeg_int.h"

static int mpeg_core(void)
{
    static const short ac[64] = {[1]=-65};
    static const short expected[] = {-11,-10,-6,-2,2,6,10,11};
    short out[64];
    mpeg_idct(ac, out);
    for (int i = 0; i < 64; ++i)
        if (out[i] != expected[i % 8]) return 11;

    static const u8 matrix[64] = {[0 ... 63]=16};
    static const u32 level[] = {GFX2_MPEG_WORD(0,1), GFX2_MPEG_WORD(1,-4)};
    u32 words[3];
    if (mpeg_iq_words(matrix, 16, 1, level, 2, words) != 2 ||
        words[0] != GFX2_MPEG_WORD(0,-1023) || words[1] != (GFX2_MPEG_WORD(1,-64) | 1)) return 12;

    static const GFX2_MpegHead head = {0};
    static const GFX2_MpegItem frame = {.pred=GFX2_MPEG_PRED_FRAME};
    static u8 uv[] = {21, 197, 44, 138};
    static struct mpeg_plan plan = {
        .head=&head, .item=&frame, .rows=8,
        .part={{.count=1, .tap={{.src={uv,4,2,1,2,0}}}}}
    };
    if (mpeg_predict(&plan, 1, 0) != 44) return 13;
    plan.part[0].tap[0].src.byte = 1;
    return mpeg_predict(&plan, 1, 0) == 138 ? 0 : 14;
}
#endif

int probe(void)
{
    static const WmGfx from_c = { .version = 1, .size = sizeof(WmGfx), .copy_window = c_copy };
    static const WmGfx from_rust = { .version = 1, .size = sizeof(WmGfx), .copy_window = rust_copy };
    GXRect r = {.x = -17, .y = 23, .w = 31, .h = 47};
    GXColor c = {1, 0xf1234567u};
    if (from_rust.copy_window(59, r, -67, 73) != -11) return 1;
    if (rust_fill(0, r, c) != -17) return 2;
    if (rust_extended(&composite.h) != -29) return 9;
#ifdef MPEG_CORE_PROBE
    int rc = mpeg_core();
    if (rc) return rc;
#endif
    if (rust_video()) return 10;
    return rust_call(&from_c);
}
