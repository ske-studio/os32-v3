#ifndef OS32_PC98_DISPLAY_ABI_H
#define OS32_PC98_DISPLAY_ABI_H
#include "os32_kapi_shared.h"

enum { PC98_BEGIN = 1, PC98_PRESENT, PC98_SCROLL, PC98_RASTER, PC98_END };
#define PC98_DISPLAY_WIDTH 640u
#define PC98_DISPLAY_PLANES 4u
#define PC98_PLANE_ROW_BYTES (PC98_DISPLAY_WIDTH / 8u)
#define PC98_DISPLAY_ROW_BYTES (PC98_PLANE_ROW_BYTES * PC98_DISPLAY_PLANES)
#define PC98_RECT_MAX 64
typedef struct { u32 x, y, width, height; } PC98Rect;
typedef struct { u32 line, index, r, g, b; } PC98Row;
typedef struct { u32 pixels, size, width, height; } PC98Begin;
typedef struct { u32 pixels, size, rects, count, previous, prev_count; } PC98Present;
typedef struct { u32 rows, count; } PC98Raster;
typedef union {
    PC98Begin begin;
    PC98Present present;
    u32 origin;
    PC98Raster raster;
} PC98Args;
#endif
