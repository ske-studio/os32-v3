#ifndef OS32_GFX_MEASURE_WIRE_H
#define OS32_GFX_MEASURE_WIRE_H

#include "types.h"

#define GFX_G5M_RUN       0x47354d31U
#define GFX_TRACE_CONTROL 0x47585443U
#define GFX_TRACE_BOUNDARY 0x47585442U
#define GFX_TRACE_POLICY     0x47585446U
#define GFX_S1_SESSION 0x47585331U
#define GFX_S1_CLOCK 0x47585333U
#define GFX_S1_CYCLE 0x47585332U
#define GFX_S1_DETAIL 0x100U
#define GFX_S1_UNTRACED 0x200U
enum gfx_s1_mode { GFX_S1_TIMING = 1, GFX_S1_PIXELS, GFX_S1_REFERENCE, GFX_S1_BREAKDOWN = 5 };
#define GFX_TRACE_BEGIN    0x80000000U
/* Query from I1 acceptance, and its kernel-only completed scan event. */
#define GFX_MAP_AUDIT_RUNS 0x474d4152U
#define GFX_MAP_AUDIT_DONE 0x474d4144U
#define GFX_TRACE_EVENT   0x47585445U

enum gfx_trace_policy { GFX_TRACE_NORMAL, GFX_TRACE_REDRAW, GFX_TRACE_FAIL_ONCE };

enum gfx_trace_kind {
    GFX_TRACE_FRAME, GFX_TRACE_PRESENT, GFX_TRACE_PACKED,
    GFX_TRACE_PLANE, GFX_TRACE_PREVIOUS, GFX_TRACE_PUT, GFX_TRACE_GET,
    GFX_TRACE_FLIP, GFX_TRACE_FAILED, GFX_S1_VISIBLE, GFX_S1_HIDDEN, GFX_S1_PRE, GFX_S1_POST,
    /* x/y/w/h are bytes stored in planes 0..3, detail is the target page. */
    GFX_S1_PLANE_TOTALS,
    /* Geometry of the bounded rectangle queue for the S1 pixel oracle. */
    GFX_S1_COPY_RECT, GFX_S1_COST, GFX_S1_TIME
};
struct gfx_trace_event {
    u32 kind, frame;
    int x, y, w, h;
    u32 bytes, detail;
};
#endif
