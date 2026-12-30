#include "mpeg_int.h"

static int floor_half(int pos)
{
    return (pos - (pos < 0)) / 2;
}

static u32 edge(int i, u32 size)
{
    if (i < 0) return 0;
    return (u32)i < size ? (u32)i : size - 1;
}

static u32 interpolate(const struct mpeg_tap *tap, u32 x, u32 b, u32 stride)
{
    const struct mpeg_view *v = &tap->src;
    int sx = 2 * (int)x + tap->dx;
    int sy = 2 * (int)b + tap->dy;
    int i = floor_half(sx), j = floor_half(sy);
    u32 fx = (u32)sx & 1, fy = (u32)sy & 1;

    /* Clamp in the reference grid before mapping to physical rows. */
    u32 parity = tap->parity;
    u32 height = stride == 1 ? v->h : (v->h + 1 - parity) / 2;
    u32 left = edge(i, v->w) * v->step + v->byte;
    u32 right = edge(i + 1, v->w) * v->step + v->byte;
    u32 top = stride * edge(j, height) + parity;
    const u8 *row = v->base + top * v->pitch;
    u32 a = row[left];
    if (!fy) return fx ? (a + row[right] + 1) / 2 : a;

    u32 bottom = stride * edge(j + 1, height) + parity;
    const u8 *next = v->base + bottom * v->pitch;
    u32 c = next[left];
    if (!fx) return (a + c + 1) / 2;
    return (a + row[right] + c + next[right] + 2) / 4;
}

u8 mpeg_predict(const struct mpeg_plan *plan, u32 x, u32 y)
{
    const GFX2_MpegItem *cmd = plan->item;
    u32 stride = cmd->pred == GFX2_MPEG_PRED_FRAME ? 1 : 2;
    u32 b = y / stride;
    u32 k = 0;
    if (cmd->pred == GFX2_MPEG_PRED_SPLIT16X8)
        k = b - plan->rows * cmd->mby >= plan->rows / 2;
    else if (stride == 2 && plan->head->picture == GFX2_MPEG_PICTURE_FRAME)
        k = y % 2;

    const struct mpeg_part *part = &plan->part[k];
    u32 p = interpolate(&part->tap[0], x, b, stride);
    if (part->count == 1) return p;
    u32 q = interpolate(&part->tap[1], x, b, stride);
    return (p + q + 1) / 2;
}
