#include "gfx2_int.h"
#include "extended.h"

struct upload {
    GFX2_ExtHeader header;
    u32 check, fmt, w, h, refs[6], input[12];
};
_Static_assert(sizeof(struct upload) == 96, "VIDEO_UPLOAD wire size");
static u8 storage[98];
static u8 *const original = storage + 1;
static struct gfx2_adapter adapter = {.flags = GFX2_AF_ACTIVE, .gen = 7};
static u32 limit, header_reads, tail_reads, other_reads;
static enum caller_origin origin;

struct gfx2_adapter *gfx2_adapter_get(u32 a) { return a == 1 ? &adapter : NULL; }
int caller_access_get_user(struct caller_access *out)
{
    *out = (struct caller_access){.origin = CALLER_USER, .owner = 11};
    return 1;
}
int copy_caller_bytes(const struct caller_access *c, const void *src, void *dst, u32 n)
{
    u32 off = (uptr)src - (uptr)original;
    if (off == 0 && n == 8) header_reads++;
    else if (off == 8 && n == 88) tail_reads++;
    else other_reads++;
    if (c->origin != origin || c->owner != 11 || off > limit || n > limit - off) return 0;
    for (u32 i = 0; i < n; i++) ((u8 *)dst)[i] = original[off + i];
    return 1;
}

/* Before 4c is linked, drive the product copy helper as its peer. A short
 * tail never reaches the transfer endpoint, even when the header is valid. */
static int copy_tail(const struct gfx2_ext_caller *caller, struct upload *local)
{
    if (!gfx2_ext_copy(caller, original, 0, &local->header, 8)) return OS32_ERR_INVAL;
    if (local->header.bytes != sizeof(*local)) return OS32_ERR_INVAL;
    if (!gfx2_ext_copy(caller, original, 8, (u8 *)local + 8, sizeof(*local) - 8))
        return OS32_ERR_INVAL;
    return 0;
}

static int probe(void)
{
    const struct gfx2_ext_caller shell = {.access = {.origin = CALLER_TRUSTED, .owner = 11}};
    struct upload cmd = {.header = {GFX2_EXT_VIDEO_UPLOAD, 96}, .fmt = 1, .w = 1, .h = 1,
        .refs = {1, 1}, .input = {0, 0, 4, 4}};
    /* Four raw bytes form one packed YUY2 cell, including the unused second Y. */
    static u8 cell[] = {41, 128, 42, 129};
    cmd.input[0] = (uptr)cell;
    for (origin = CALLER_TRUSTED; origin <= CALLER_USER; origin++) {
        for (int input = 0; input < 4; input++) {
            cmd.header.bytes = input == 0 ? 95 : input == 1 ? 8 : 96;
            limit = input == 2 ? 95 : 96;
            for (u32 i = 0; i < sizeof(cmd); i++) original[i] = ((const u8 *)&cmd)[i];
            header_reads = tail_reads = other_reads = 0;
            const GFX2_ExtHeader *h = (const void *)original;
            int rc = origin == CALLER_USER ? gfx2_extended(1, 7, h) : gfx2_extended_for(&shell, 1, 7, h);
            if (header_reads != 1 || other_reads) return 1;
            if (input < 2) {
                if (tail_reads || rc != (input == 1 ? OS32_ERR_NOSYS : OS32_ERR_INVAL)) return 2;
            } else if (tail_reads || rc != OS32_ERR_INVAL) return 3;

            struct gfx2_ext_caller peer = {.access = {.origin = origin, .owner = 11}};
            struct upload local = {0};
            header_reads = tail_reads = other_reads = 0;
            rc = copy_tail(&peer, &local);
            if (header_reads != 1 || other_reads || tail_reads != (input >= 2)) return 5;
            if (input == 3) {
                if (rc || local.input[0] != (uptr)cell || local.refs[0] != 1) return 5;
            } else if (rc != OS32_ERR_INVAL || local.input[0]) return 5;
        }
    }
    return 4; /* K0a dispatch accepts only the 8-byte reservation. */
}

void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(probe()));
    __builtin_unreachable();
}
