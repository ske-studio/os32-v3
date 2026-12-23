/* D4 §5: compare packed snapshots and padded live planes at the row interface. */
#include "../fail.h"
#include "video.h"
#include "kstring.h"

void *kmemcpy(void *dst, const void *src, u32 n)
{
    for (u32 i = 0; i < n; i++) ((u8 *)dst)[i] = ((const u8 *)src)[i];
    return dst;
}

static int matches(const struct video_read_view *v, const GFX2_VideoBlit *b,
                   int x, int y, u32 count, const u32 *expected)
{
    struct video_read_view live = {.fmt = v->fmt, .w = v->w, .h = v->h, .n = v->n};
    struct caller_access caller = {0};
    struct gfx2_surf surfaces[3] = {0};
    u8 data[3][64] = {0};
    u32 a[8] = {0}, s[8] = {0};
    for (u32 p = 0; p < v->n; p++) {
        u32 rows = p ? (v->h + 1) / 2 : v->h, pitch = v->pitch[p] + 3;
        surfaces[p].kva = data[p];
        live.live[p] = (struct video_view){&surfaces[p], v->pitch[p], rows, pitch, VIDEO_KVA};
        for (u32 j = 0; j < rows; j++)
            kmemcpy(data[p] + j * pitch, v->snapshot[p] + j * v->pitch[p], v->pitch[p]);
    }
    if (video_sample_row(0, v, b, x, y, count, s) ||
        video_sample_row(&caller, &live, b, x, y, count, a)) return 0;
    for (u32 i = 0; i < count; i++)
        if (a[i] != expected[i] || s[i] != a[i]) return 0;
    return !a[count] && !s[count];
}

static int probe(void)
{
    const u8 yuy[] = {16,90,81,240,81,128,0,128}, uyv[] = {90,16,240,81,128,81,128,0};
    struct video_read_view v = {.w = 3, .h = 1, .n = 1, .pitch = {8}};
    GFX2_VideoBlit b = {.op = GFX2_VIDEO_OP_CONVERT, .src = {0,0,3,1}, .target = {0,0,3,1}};
    const u32 packed[] = {0xffb30000,0xffff0000,0xff4c4c4c};
    for (v.fmt = GFX2_VIDEO_FMT_YUY2; v.fmt <= GFX2_VIDEO_FMT_UYVY; v.fmt++) {
        v.snapshot[0] = v.fmt == GFX2_VIDEO_FMT_YUY2 ? yuy : uyv;
        if (!matches(&v, &b, 0, 0, 3, packed)) FAIL("packed chroma");
    }

    const u8 luma[] = {16,16,16,16,81,81,16,81,81};
    const u8 u[] = {90,128,90,240}, cr[] = {240,240,128,90};
    const u8 uv[] = {90,240,128,240,90,128,240,90};
    const u32 crop[] = {0xffff0000,0xffff004c,0xff4c5b00,0xff0f3fff};
    b.src = (GXRect){1,1,2,2};
    b.target = (GXRect){0,0,2,2};
    v = (struct video_read_view){.w = 3, .h = 3, .n = 3, .pitch = {3,2,2}, .snapshot = {luma}};
    for (v.fmt = GFX2_VIDEO_FMT_I420; v.fmt <= GFX2_VIDEO_FMT_NV12; v.fmt++) {
        v.snapshot[1] = v.fmt == GFX2_VIDEO_FMT_I420 ? u : cr;
        v.snapshot[2] = v.fmt == GFX2_VIDEO_FMT_I420 ? cr : u;
        if (v.fmt == GFX2_VIDEO_FMT_NV12) {
            v.n = 2; v.pitch[1] = 4; v.snapshot[1] = uv; v.snapshot[2] = 0;
        }
        for (int j = 0; j < 2; j++)
            if (!matches(&v, &b, 0, j, 2, crop + 2*j)) FAIL("planar chroma");
    }
    v.fmt = GFX2_VIDEO_FMT_NV12;
    b.correct = 1;
    b.matrix[2] = b.matrix[5] = b.matrix[8] = 256;
    if (!matches(&v, &b, 0, 0, 1, (u32[]){0xff0000ff})) FAIL("channel swap");

    /* D4 §2: (16,90,240) -> (179,0,0), (235,128,128) -> (255,255,255).
       At t=128 the rounded RGB midpoint is (217,128,128). */
    const u8 color[] = {16,90,16,240,235,128,0,128};
    v = (struct video_read_view){.fmt = GFX2_VIDEO_FMT_YUY2, .w = 3, .h = 1, .n = 1,
                                 .pitch = {8}, .snapshot = {color}};
    b = (GFX2_VideoBlit){.op = GFX2_VIDEO_OP_BLIT, .filter = GFX2_VIDEO_FILTER_BILINEAR,
                         .src = {1,0,2,1}, .target = {0,0,1,1}};
    if (!matches(&v, &b, 0, 0, 1, (u32[]){0xffd98080})) FAIL("RGB interpolation");

    const u8 ramp[] = {16,128,235,128};
    v = (struct video_read_view){.fmt = GFX2_VIDEO_FMT_YUY2, .w = 2, .h = 1, .n = 1,
                                 .pitch = {4}, .snapshot = {ramp}};
    b = (GFX2_VideoBlit){.op = GFX2_VIDEO_OP_BLIT, .src = {0,0,2,1}, .target = {-2,-1,4,3}};
    const u8 gray[][4] = {{0,0,255,255},{0,64,191,255},{0,52,203,255}};
    for (b.filter = 1; b.filter <= 3; b.filter++) {
        u32 row[4];
        for (int i = 0; i < 4; i++) row[i] = 0xff000000u | gray[b.filter-1][i] * 0x010101u;
        if (!matches(&v, &b, -2, 1, 4, row)) FAIL("filter weights");
        if (!matches(&v, &b, 0, 1, 2, row + 2)) FAIL("clip origin");
    }
    b.filter = GFX2_VIDEO_FILTER_BILINEAR;
    b.correct = 1;
    b.matrix[0] = 512; b.matrix[5] = 256; b.matrix[7] = -100*256;
    if (!matches(&v, &b, -1, 0, 2, (u32[]){0xff800000,0xffff5b00})) FAIL("matrix order");

    /* Horizontal cubic results (-6,203) and (52,-18), vertical phase 1/4. */
    const u8 diagonal[] = {16,128,16,128,235,128,0,128,235,128,16,128,16,128,0,128};
    v.w = 3; v.h = 2; v.pitch[0] = 8; v.snapshot[0] = diagonal;
    b = (GFX2_VideoBlit){.op = GFX2_VIDEO_OP_BLIT, .filter = GFX2_VIDEO_FILTER_BICUBIC,
                         .src = {0,0,3,2}, .target = {-1,-1,6,4}};
    if (!matches(&v, &b, 0, 0, 1, (u32[]){0xff242424}) ||
        !matches(&v, &b, 2, 0, 1, (u32[]){0xff262626})) FAIL("signed intermediate");
    return 0;
}

void _start(void)
{
    int rc = probe();
    __asm__ volatile("int $0x80" : : "a"(1), "b"(rc));
    for (;;) {}
}
