#include "gfx2_mpeg_prefix.c"

/* The independent shlib's slot 125 forwards to the child-supplied probe.
 * 6f replaces this callback with the product ZERO reconstruction. */
struct child_queue {
    int (*run)(struct child_queue *, const void *);
    struct gfx2_adapter *adapter;
    GFX2_Op op;
    u32 count, submissions;
};
static struct child_queue owner, empty;
static u8 predicted;

static int zero_probe(struct child_queue *queue, const void *cmd)
{
    const GFX2_ExtHeader *header = cmd;
    if (header->code != 6 || header->bytes != 412) return OS32_ERR_INVAL;
    if (queue->count) {
        u32 done, f;
        queue->submissions++;
        if (gfx2_submit(queue->adapter->index, &queue->op, 1, queue->adapter->gen,
                        &done, &f) || done != 1 || !f) return OS32_ERR_IO;
        queue->count = 0;
        if (gfx2_fence_wait(queue->adapter->index, f, 100)) return OS32_ERR_IO;
    }
    /* Zero displacement and zero residual: observe the retired reference. */
    predicted = *reference;
    return 0;
}

extern const u8 packaged[], packaged_end[];
static int child(void)
{
    struct gfx2_adapter *a;
    u32 sid;
    if (setup_device(&a, &sid)) return 1;
    int rc;
    struct gfx2_surf *plane = gfx2_surf_get(sid, app.owner, &rc);
    if (!plane || !plane->kva) return 1;
    reference = plane->kva;
    *reference = 17;
    owner.run = empty.run = zero_probe;
    owner.adapter = empty.adapter = a;
    owner.op = (GFX2_Op){.op=GFX2_OP_FILL, .dst=sid, .dw=1, .dh=1,
                         .rop=GFX2_ROP_PATCOPY, .fg.v=93};
    owner.count = 1;
    const u32 *outer = (const u32 *)packaged;
    u32 header = outer[1], bytes = outer[5], base = outer[10];
    if (header != 64 || header + bytes != (u32)(packaged_end - packaged) ||
        base != 0x80000000u || bytes > 0x80000u) return 1;
    u32 args[] = {base, 0x80000, 7, 0x32, U32_MAX, 0};
    if ((u32)host_call(90, (u32)args, 0) != base) return 1;
    kmemcpy((void *)base, packaged + header, bytes);
    const u32 *table = (const u32 *)base;
    if (table[1] != 4 || table[2] != 126) return 1;
    int (*block)(struct child_queue *, const void *) = (void *)table[8 + 125];
    u32 payload[103] = {6, 412};
    payload[12/4] = payload[48/4] = 3; /* I420 dst/src, one valid luma sample. */
    payload[16/4] = payload[20/4] = payload[52/4] = payload[56/4] = 1;
    for (u32 i = 0; i < 3; i++) {
        payload[24/4 + 2*i] = 4+i; payload[24/4 + 2*i+1] = 1;
        payload[60/4 + 2*i] = 1+i; payload[60/4 + 2*i+1] = 1;
    }
    payload[144/4] = 1; /* frame prediction */
    payload[148/4] = 2; /* ZERO */
    payload[156/4] = 1; /* first source */
    if (block(&owner, payload) || owner.submissions != 1 || waits != 1 ||
        empty.submissions || owner.count || predicted != 93) return 2;
    return 0;
}

void child_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(child()));
    __builtin_unreachable();
}
