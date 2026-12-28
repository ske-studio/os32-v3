#ifndef OS32_GFX2_VIDEO_H
#define OS32_GFX2_VIDEO_H

#include "os32_gfx2.h"
#include "os32_gfx2_draw.h"

typedef struct {
    unsigned long sid, gen;
} GFX2_VideoRef;

typedef struct {
    unsigned long fmt, w, h;
    GFX2_VideoRef p[3];
} GFX2_VideoFrame;

/* gfx2_extended: 0 done, 1 need input, 2 end, negative error. */
typedef struct {
    GFX2_ExtHeader h;
    unsigned long action, codec;
    GFX2_VideoRef packet;
    unsigned long offset, length;
    GFX2_VideoFrame dst;
} GFX2_VideoDecode;

typedef struct {
    unsigned long base, offset, pitch, bytes;
} GFX2_VideoInput;

typedef struct {
    GFX2_ExtHeader h;
    unsigned long check;
    GFX2_VideoFrame f;
    GFX2_VideoInput in[3];
} GFX2_VideoUpload;

typedef struct {
    GFX2_ExtHeader h;
    unsigned long check;
    GFX2_VideoFrame f;
    GFX2_VideoRef dst;
    GXRect src, target;
    unsigned long op, filter, correct;
    int matrix[12];
} GFX2_VideoBlit;

typedef struct {
    unsigned long a, ag;
    GFX2_VideoFrame frame;
} GFX2_VideoAllocation;

typedef struct {
    unsigned long check;
    GFX2_VideoFrame f;
    GXRect src, target;
    unsigned long op, filter, correct;
    int matrix[12];
} GFX2_VideoBlitArgs;

typedef char gfx2_chk_VideoRef[sizeof(unsigned long) != 4 || sizeof(GFX2_VideoRef) == 8 ? 1 : -1];
typedef char gfx2_chk_VideoFrame[sizeof(unsigned long) != 4 || sizeof(GFX2_VideoFrame) == 36 ? 1 : -1];
typedef char gfx2_chk_VideoDecode[sizeof(unsigned long) != 4 || sizeof(GFX2_VideoDecode) == 68 ? 1 : -1];
typedef char gfx2_chk_VideoInput[sizeof(unsigned long) != 4 || sizeof(GFX2_VideoInput) == 16 ? 1 : -1];
typedef char gfx2_chk_VideoUpload[sizeof(unsigned long) != 4 || sizeof(GFX2_VideoUpload) == 96 ? 1 : -1];
typedef char gfx2_chk_VideoBlit[sizeof(unsigned long) != 4 || sizeof(GFX2_VideoBlit) == 148 ? 1 : -1];
typedef char gfx2_chk_VideoAllocation[sizeof(unsigned long) != 4 || sizeof(GFX2_VideoAllocation) == 44 ? 1 : -1];
typedef char gfx2_chk_VideoBlitArgs[sizeof(unsigned long) != 4 || sizeof(GFX2_VideoBlitArgs) == 132 ? 1 : -1];

#define GFX2_VIDEO_START 1u
#define GFX2_VIDEO_INPUT 2u
#define GFX2_VIDEO_OUTPUT 3u
#define GFX2_VIDEO_DRAIN 4u
#define GFX2_VIDEO_RESET 5u
#define GFX2_VIDEO_MPEG1 1u
#define GFX2_VIDEO_MPEG2 2u
#define GFX2_VIDEO_FMT_YUY2 1u
#define GFX2_VIDEO_FMT_UYVY 2u
#define GFX2_VIDEO_FMT_I420 3u
#define GFX2_VIDEO_FMT_YV12 4u
#define GFX2_VIDEO_FMT_NV12 5u
#define GFX2_VIDEO_OP_UPLOAD 1u
#define GFX2_VIDEO_OP_CONVERT 2u
#define GFX2_VIDEO_OP_BLIT 3u
#define GFX2_VIDEO_FILTER_NONE 0u
#define GFX2_VIDEO_FILTER_NEAREST 1u
#define GFX2_VIDEO_FILTER_BILINEAR 2u
#define GFX2_VIDEO_FILTER_BICUBIC 3u
#define GFX2_VIDEO_CORRECT_NONE 0u
#define GFX2_VIDEO_CORRECT_MATRIX 1u
#define GFX2_VIDEO_CAP(op, f, k) (0x10000u + ((op) << 8) + ((f) << 4) + (k))
#define GFX2_VIDEO_CAP_CORRECT 0x1000u

int gfx2_video_create(unsigned long a, unsigned long ag, unsigned long fmt, unsigned long w,
                      unsigned long h, unsigned long pool, GFX2_VideoAllocation *out);
int gfx2_video_free(unsigned long a, unsigned long ag, GFX2_VideoAllocation *inout);
int gfx2_video_upload(GX *g, const GFX2_VideoUpload *cmd);
int gfx2_video_blit(GX *g, GXSurface *dst, const GFX2_VideoBlitArgs *args);

typedef struct {
    GFX2_ExtHeader h;
    unsigned long check;
    GFX2_VideoFrame f;
    unsigned long head;
    GXRect src, target;
    unsigned long filter;
    unsigned long key_mode /* 0 無し 1 先の鍵 */, key;
} GFX2_VideoOverlaySet;

typedef struct {
    GFX2_ExtHeader h;
    unsigned long check, head;
} GFX2_VideoOverlayOff;

typedef char gfx2_chk_VideoOverlaySet[sizeof(unsigned long) != 4 || sizeof(GFX2_VideoOverlaySet) == 96 ? 1 : -1];
typedef char gfx2_chk_VideoOverlayOff[sizeof(unsigned long) != 4 || sizeof(GFX2_VideoOverlayOff) == 16 ? 1 : -1];

#endif
