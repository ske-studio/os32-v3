/* Packed alias provider for public submit tests. */
#define GFX2_OVERLAP_FIXTURE
#define _start backing_start
#include "gfx2_backing.c"
#undef _start

static u8 scratch[32768];
static int allocated, deny_alloc;
void *kzalloc(u32 size) { __builtin_trap(); }
void *kmalloc(u32 size)
{
    if (deny_alloc || size > sizeof(scratch)) return NULL;
    if (allocated) __builtin_trap();
    allocated = 1;
    return scratch;
}
void kfree(void *p)
{
    if (!allocated || p != scratch) __builtin_trap();
    allocated = 0;
}

static struct gfx2_adapter *device;
static void dac_set(int first, int count, const u8 *rgb) {}
static int start_provider(void)
{
    static const GfxMode mode = {.width=640, .height=480, .format=GFX2_FMT_INDEX8};
    trident.modes = &mode;
    trident.mode_count = 1;
    trident.set_palette = dac_set;
    int rc = gfx2_adapter_register(display_provider_for(&trident), GFX2_AF_ACTIVE);
    device = gfx2_active();
    return rc || !device;
}

static u32 alias(u8 *base, u16 w, u16 h, u32 fmt, u32 pitch, u8 role)
{
    struct gfx2_surf *s;
    struct gfx2_alias_desc desc = {.adapter=device->index, .role=role, .w=w, .h=h,
        .fmt=fmt, .pool=GFX2_POOL_SYSMEM, .bytes=pitch*h, .pitch=pitch, .kva=base};
    if (gfx2_surf_alias(device, &desc, &s)) __builtin_trap();
    return s->sid;
}

static int submit(GFX2_Op *ops, u32 count)
{
    u32 done, fence;
    int rc = gfx2_submit(device->index, ops, count, device->gen, &done, &fence);
    if (allocated || done != (rc ? 0 : count)) __builtin_trap();
    return rc;
}
