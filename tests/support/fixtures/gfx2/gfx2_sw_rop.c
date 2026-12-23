#include "../fail.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"
u8 gfx2_sw_rowbuf[2][GFX2_SW_ROW_BYTES];
static u8 sync_pixels[8];
static int fail_write;
int gfxsync_read_rows(GfxSyncCtx *c, u32 x, u32 y, u32 w, u32 h, u8 *p, u32 pitch)
{ (void)c; (void)y; (void)h; (void)pitch; for (u32 i = 0; i < w; ++i) p[i] = sync_pixels[x+i]; return 0; }
int gfxsync_write_rows(GfxSyncCtx *c, u32 x, u32 y, u32 w, u32 h, const u8 *p, u32 pitch)
{ (void)c; (void)y; (void)h; (void)pitch; if (fail_write) return OS32_ERR_IO; for (u32 i = 0; i < w; ++i) sync_pixels[x+i] = p[i]; return 0; }
static int test(void)
{
    u8 dst[8] = {15,15,15,15,15,15,15,15}, src[8] = {255,255,255,255,255,255,255,255};
    GFX2_Op op = { .op = GFX2_OP_COPY, .rop = 0x66, .dw = 8, .dh = 1 };
    struct gfx2_pattern pat = { .kind = 1, .mono = {0xaa}, .fg = {255,0}, .bg = {0,0} };
    struct gfx2_exec ex = { .op = &op, .dv = { .base = dst, .pitch = 8, .fmt = 1 },
        .sv = { .base = src, .pitch = 8, .fmt = 1 }, .clip = {0,0,8,1}, .pat = &pat };
    struct gfx2_rect t;
    if (gfx2_sw_rop(&ex, &t) || t.w != 8 || t.h != 1) FAIL("probe exit 1");
    for (int i = 0; i < 8; ++i) if (dst[i] != 0xf0) FAIL("rop pixels");
    for (int i = 0; i < 8; ++i) dst[i] = 15;
    op.op = GFX2_OP_FILL; op.rop = 0x5a; op.flags = GFX2_F_PAT;
    if (gfx2_sw_rop(&ex, &t)) FAIL("probe exit 3");
    for (int i = 0; i < 8; ++i) if (dst[i] != (i % 2 ? 15 : 0xf0)) FAIL("probe exit 4");
    pat.mono[0] = 0; pat.bg.x = GFX2_CX_TRANSPARENT;
    if (gfx2_sw_rop(&ex, &t) || t.w || t.h) FAIL("probe exit 5");
    op.flags = 0; op.fg.v = 0xff; ex.dv.sync = (GfxSyncCtx *)1;
    fail_write = 1;
    if (gfx2_sw_rop(&ex, &t) != OS32_ERR_IO || t.h) FAIL("probe exit 6");
    fail_write = 0;
    if (gfx2_sw_rop(&ex, &t) || sync_pixels[0] != 0xff) FAIL("probe exit 7");
    ex.dv.sync = 0; ex.sv.base = dst; ex.src = ex.dst;
    for (int i = 0; i < 8; ++i) dst[i] = i;
    op.op = GFX2_OP_COPY; op.rop = 0xcc; op.dx = 2;
    ex.clip = (struct gfx2_rect){2,0,6,1};
    if (gfx2_sw_rop(&ex, &t)) FAIL("probe exit 8");
    for (int i = 2; i < 8; ++i) if (dst[i] != i - 2) FAIL("probe exit 9");
    return 0;
}
void _start(void) { int rc = test(); __asm__ volatile("int $0x80" : : "a"(1), "b"(rc)); __builtin_unreachable(); }
