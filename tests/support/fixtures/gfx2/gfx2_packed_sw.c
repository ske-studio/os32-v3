#include "gfx2_sw.h"
#include "kstring.h"
int gfx2_draw_wait(struct gfx2_binding *b) { if (b->backing) __builtin_trap(); return 0; }
u8 gfx2_sw_rowbuf[2][GFX2_SW_ROW_BYTES];
enum { W = 16, H = 8 };
struct draw { u8 px[H][W]; int reads, writes; };
static u8 dirty[H][W]; static int notes;
static int rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    struct draw *d = ctx;
    for (int j = 0; j < r->h; j++) for (int i = 0; i < r->w; i++) {
        if (write) d->px[r->y + j][r->x + i] = p[j * pitch + i];
        else p[j * pitch + i] = d->px[r->y + j][r->x + i];
    }
    if (write) d->writes++; else d->reads++;
    return 0;
}
static void note(void *ctx, const struct gfx2_rect *r)
{
    (void)ctx; notes++;
    for (int j = 0; j < r->h; j++) for (int i = 0; i < r->w; i++) dirty[r->y + j][r->x + i] = 1;
}
static const struct native_ops ops = {.rows = rows};
static struct draw d0, d1;
static struct gfx2_adapter a;
static struct gfx2_surf ds = {.role = GFX2_ROLE_DRAW, .w = W, .h = H}, ss, ds1 = {.role = GFX2_ROLE_DRAW, .head = 1, .w = W, .h = H};
static void reset(void)
{
    kmemset(dirty, 0, sizeof(dirty)); notes = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { d0.px[y][x] = (u8)(100 + y * W + x); d1.px[y][x] = 0; }
    d0.reads = d0.writes = d1.reads = d1.writes = 0;
}
static int count_dirty(void) { int n = 0; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) n += dirty[y][x]; return n; }
int main(void)
{
    struct gfx2_binding *b0 = &a.head[0].binding, *b1 = &a.head[1].binding;
    const struct native_changes ch = {b0, note};
    u32 how;
    a.heads = 2;
    b0->ops = b1->ops = &ops; b0->screen.ctx = &d0; b1->screen.ctx = &d1;
    b0->screen.transfer_fmt = b1->screen.transfer_fmt = GFX2_FMT_INDEX8;
    b0->screen.display_fmt = b1->screen.display_fmt = GFX2_FMT_INDEX8;
    /* A: sparse MONO */
    reset();
    static const u8 bits[2] = {0xa0, 0x50};
    GFX2_Op op = {.op = GFX2_OP_MONO, .dx = 2, .dy = 1, .dw = 8, .dh = 2, .fg = {200, 0}, .bg = {0, GFX2_CX_TRANSPARENT}};
    struct gfx2_exec ex = {.op = &op, .dst = &ds, .clip = {2, 1, 8, 2}, .cpu = bits, .cpu_pitch = 1};
    how = 0; gfx2_packed_check(&a, &ex, &how);
    if (how != GFX2_HOW_SW) return 1;
    if (gfx2_packed_sw(0, b0, &ex, &ch)) return 2;
    if (d0.px[1][2] != 200 || d0.px[1][4] != 200 || d0.px[1][3] != 100 + W + 3 || d0.px[2][2] != 100 + 2 * W + 2 ||
        count_dirty() != 4 || !dirty[1][2] || !dirty[1][4] || !dirty[2][3] || !dirty[2][5] ||
        d0.px[2][3] != 200 || d0.px[2][5] != 200 || notes != 4 || d0.writes != 4 || d0.reads) return 3;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int set = (y == 1 && (x == 2 || x == 4)) || (y == 2 && (x == 3 || x == 5));
        if (dirty[y][x] != set || d0.px[y][x] != (set ? 200 : 100 + y*W + x)) return 3;
    }
    /* B: all transparent */
    reset();
    static const u8 zero[2] = {0, 0};
    ex.cpu = zero;
    if (gfx2_packed_sw(0, b0, &ex, &ch) || notes || d0.writes || d0.reads) return 4;
    /* opaque MONO: dense, one notification */
    reset(); op.bg.x = 0; op.bg.v = 9; ex.cpu = bits;
    if (gfx2_packed_sw(0, b0, &ex, &ch) || notes != 1 || count_dirty() != 16 || d0.px[1][3] != 9 || d0.px[1][2] != 200) return 5;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int inside = y >= 1 && y <= 2 && x >= 2 && x < 10;
        int value = 100 + y*W + x;
        if (inside) value = bits[y-1] & (0x80u >> (x-2)) ? 200 : 9;
        if (dirty[y][x] != inside || d0.px[y][x] != value) return 5;
    }
    /* FILL */
    reset(); op = (GFX2_Op){.op = GFX2_OP_FILL, .rop = GFX2_ROP_PATCOPY, .dx = 0, .dy = 0, .dw = 3, .dh = 2, .fg = {255, 0}};
    ex = (struct gfx2_exec){.op = &op, .dst = &ds, .clip = {0, 0, 3, 2}};
    how = 0; gfx2_packed_check(&a, &ex, &how);
    if (how != GFX2_HOW_SW || gfx2_packed_sw(0, b0, &ex, &ch) || d0.px[1][2] != 255 || d0.px[1][3] != 100 + W + 3 || count_dirty() != 6 || notes != 1) return 6;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int filled = x < 3 && y < 2;
        if (dirty[y][x] != filled || d0.px[y][x] != (filled ? 255 : 100 + y*W + x)) return 6;
    }
    op.rop = 0x55; how = 0; gfx2_packed_check(&a, &ex, &how);
    if (how != GFX2_HOW_NOSUPPORT) return 7;
    /* C: keyed COPY S -> D, S pitch 7 */
    reset();
    static u8 sp[3 * 7] = {7, 9, 7, 9, 0xee, 0xee, 0xee,  9, 7, 7, 9, 0xee, 0xee, 0xee,  7, 7, 7, 7, 0xee, 0xee, 0xee};
    d0.px[2][6] = 9;
    ss = (struct gfx2_surf){.fmt = GFX2_FMT_INDEX8, .pool = GFX2_POOL_SYSMEM, .kva = sp, .pitch = 7, .w = 4, .h = 3};
    op = (GFX2_Op){.op = GFX2_OP_COPY, .rop = GFX2_ROP_SRCCOPY, .flags = GFX2_F_SRCKEY, .dx = 5, .dy = 2, .dw = 4, .dh = 3, .sw = 4, .sh = 3, .skey = {7, 7}};
    ex = (struct gfx2_exec){.op = &op, .dst = &ds, .src = &ss, .clip = {5, 2, 4, 3}, .sv = {.base = sp, .pitch = 7, .w = 4, .h = 3, .fmt = GFX2_FMT_INDEX8}};
    how = 0; gfx2_packed_check(&a, &ex, &how);
    if (how != GFX2_HOW_SW || gfx2_packed_sw(0, b0, &ex, &ch)) return 8;
    if (d0.px[2][6] != 9 || d0.px[2][8] != 9 || d0.px[2][5] != 100 + 2 * W + 5 || d0.px[3][5] != 9 || d0.px[3][8] != 9 ||
        d0.px[3][6] != 100 + 3 * W + 6 || count_dirty() != 4 || notes != 4 || d0.writes != 4 || d0.px[4][5] != 100 + 4 * W + 5) return 9;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int copied = x >= 5 && x < 9 && y >= 2 && y < 5 && sp[(y-2)*7+x-5] != 7;
        if (dirty[y][x] != copied || d0.px[y][x] != (copied ? 9 : 100+y*W+x)) return 9;
    }
    /* D: D -> S, different pitch, no D notification */
    reset();
    static u8 dp[2 * 11]; kmemset(dp, 0xcc, sizeof(dp));
    ss = (struct gfx2_surf){.fmt = GFX2_FMT_INDEX8, .pool = GFX2_POOL_SYSMEM, .kva = dp, .pitch = 11, .w = 4, .h = 2};
    op = (GFX2_Op){.op = GFX2_OP_COPY, .rop = GFX2_ROP_SRCCOPY, .dx = 1, .dy = 0, .dw = 3, .dh = 2, .sx = 4, .sy = 5, .sw = 3, .sh = 2};
    ex = (struct gfx2_exec){.op = &op, .dst = &ss, .src = &ds, .clip = {1, 0, 3, 2}, .dv = {.base = dp, .pitch = 11, .w = 4, .h = 2, .fmt = GFX2_FMT_INDEX8}};
    how = 0; gfx2_packed_check(&a, &ex, &how);
    if (how != GFX2_HOW_SW || gfx2_packed_sw(b0, 0, &ex, &ch)) return 10;
    if (dp[0] != 0xcc || dp[1] != 100 + 5 * W + 4 || dp[3] != 100 + 5 * W + 6 || dp[4] != 0xcc || dp[11 + 1] != 100 + 6 * W + 4 ||
        dp[11 + 4] != 0xcc || notes || d0.writes || d0.reads != 2) return 11;
    for (unsigned i = 0; i < sizeof(dp); i++) {
        unsigned x = i % 11, y = i / 11;
        if (dp[i] != (x >= 1 && x <= 3 ? d0.px[5+y][3+x] : 0xcc)) return 11;
    }
    /* E: overlapping D -> D right-down with key holes */
    reset();
    u8 before[H][W]; kmemcpy(before, d0.px, sizeof(before));
    before[1][2] = d0.px[1][2] = 7; before[2][3] = d0.px[2][3] = 7;
    op = (GFX2_Op){.op = GFX2_OP_COPY, .rop = GFX2_ROP_SRCCOPY, .flags = GFX2_F_SRCKEY, .dx = 2, .dy = 2, .dw = 5, .dh = 4, .sx = 1, .sy = 1, .sw = 5, .sh = 4, .skey = {7, 7}};
    ex = (struct gfx2_exec){.op = &op, .dst = &ds, .src = &ds, .clip = {2, 2, 5, 4}};
    how = 0; gfx2_packed_check(&a, &ex, &how);
    if (how != GFX2_HOW_SW || gfx2_packed_sw(b0, b0, &ex, &ch)) return 12;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int in = x >= 2 && x < 7 && y >= 2 && y < 6;
        u8 s = in ? before[y - 1][x - 1] : 0;
        u8 want = in && s != 7 ? s : before[y][x];
        if (d0.px[y][x] != want || dirty[y][x] != (in && s != 7)) return 13;
    }
    /* F: D(head0) -> D(head1), DSTKEY */
    reset(); d1.px[0][1] = 5;
    const struct native_changes ch1 = {b1, note};
    op = (GFX2_Op){.op = GFX2_OP_COPY, .rop = GFX2_ROP_SRCCOPY, .flags = GFX2_F_DSTKEY, .dx = 0, .dy = 0, .dw = 3, .dh = 1, .sx = 0, .sy = 0, .sw = 3, .sh = 1, .dkey = {5, 5}};
    ex = (struct gfx2_exec){.op = &op, .dst = &ds1, .src = &ds, .clip = {0, 0, 3, 1}};
    if (gfx2_packed_sw(b0, b1, &ex, &ch1) || d1.px[0][1] != 101 || d1.px[0][0] || d1.px[0][2] || count_dirty() != 1 || d0.writes) return 14;
    /* size mismatch and colour range */
    op.sw = 2; how = 0; if (gfx2_packed_check(&a, &ex, &how) || how != GFX2_HOW_NOSUPPORT) return 16;
    op = (GFX2_Op){.op = GFX2_OP_FILL, .rop = GFX2_ROP_PATCOPY, .dw = 1, .dh = 1, .fg = {256, 0}};
    ex = (struct gfx2_exec){.op = &op, .dst = &ds, .clip = {0, 0, 1, 1}};
    if (gfx2_packed_check(&a, &ex, &how) != OS32_ERR_INVAL) return 17;

    /* row buffer bound */
    op = (GFX2_Op){.op = GFX2_OP_FILL, .rop = GFX2_ROP_PATCOPY, .dw = 1, .dh = 1, .fg = {1, 0}};
    ex = (struct gfx2_exec){.op = &op, .dst = &ds1, .clip = {0, 0, GFX2_SW_ROW_BYTES, 1}};
    how = 0; if (gfx2_packed_check(&a, &ex, &how) || how != GFX2_HOW_SW) return 18;
    ex.clip.w = GFX2_SW_ROW_BYTES + 1; op.fg.v = 256;
    how = 0; if (gfx2_packed_check(&a, &ex, &how) || how != GFX2_HOW_NOSUPPORT) return 19;
    op.fg.v = 255; ex.clip.w = 1;
    /* unsupported shapes */
    b1->screen.transfer_fmt = GFX2_FMT_XRGB8888; how = 0; gfx2_packed_check(&a, &ex, &how);
    if (how != GFX2_HOW_NOSUPPORT) return 15;
    return 0;
}
void _start(void) { int rc = main(); __asm__ volatile("int $0x80" : : "a"(1), "b"(rc)); __builtin_unreachable(); }
