#ifndef GFX2_VIDEO_H
#define GFX2_VIDEO_H

#include "os32_gfx2.h"

struct gfx2_video_plane { unsigned long fmt, w, h, row_bytes; };  /* セルの形式・寸法・1 行の有効バイト */
static inline unsigned gfx2_video_planes(unsigned long f, unsigned long w, unsigned long h,
                                         struct gfx2_video_plane p[3])
{   /* 呼ぶ側が先に f は 1..5、w・h は 1..65535 を確かめる（その後は 32 bit で溢れない）。戻りは plane の数 */
    unsigned long c = (w + 1) / 2, r = (h + 1) / 2;
    if (f <= 2) { p[0] = (struct gfx2_video_plane){GFX2_FMT_XRGB8888, c, h, 4 * c}; return 1; }
    p[0] = (struct gfx2_video_plane){GFX2_FMT_INDEX8, w, h, w};
    if (f == 5) { p[1] = (struct gfx2_video_plane){GFX2_FMT_RGB565, c, r, 2 * c}; return 2; }
    p[1] = p[2] = (struct gfx2_video_plane){GFX2_FMT_INDEX8, c, r, c};
    return 3;
}

#endif
