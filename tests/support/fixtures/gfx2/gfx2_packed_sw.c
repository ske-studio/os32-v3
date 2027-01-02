#define GFX2_EXT_DRAW_FIXTURE
#define GFX2_PIXEL_POOL_FIXTURE
#define GFX2_OVERLAP_FIXTURE
#include "gfx2_backing.c"

#ifdef __PPC__
int display_provider_present_ok(void) { return 1; }
void *memcpy(void *, const void *, u32) __attribute__((alias("kmemcpy")));
void *memset(void *, int, u32) __attribute__((alias("kmemset")));
#endif

static u8 arena[3][1024];
static unsigned live, cpp=1;
void *kmalloc(u32 n) { return n<=sizeof(arena[0]) && live<3 ? arena[live++] : NULL; }
void kfree(void *p) { if (!live || arena[--live]!=p) __builtin_trap(); }
void gfxsync_profile(const GfxSyncCtx *ctx, char out[16]) { __builtin_trap(); }
int gfx2_binding_get(struct gfx2_adapter *a, u32 head, struct gfx2_binding **out)
{ *out=&a->head[head].binding; return 0; }
static int check_native(void *ctx, const struct gfx2_exec *e, u32 *how)
{ *how=GFX2_HOW_NOSUPPORT; return 0; }
static int check(void *ctx, const struct gfx2_exec *e) { return OS32_ERR_NOSYS; }
static int head(void *ctx, u32 h, GFX2_HeadInfo *out)
{ *out=(GFX2_HeadInfo){.attached=1}; return 0; }
static int stop(void *ctx) { return 0; }
static const GfxBackendV2 backend={.enum_head=head,.check=check,.stop=stop};
enum { W = 16, H = 8 };
struct draw { u8 px[H][W*4]; int reads, writes; };
static u8 dirty[H][W]; static int notes;
static int rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    struct draw *d = ctx;
    if (pitch<cpp*r->w) return OS32_ERR_INVAL;
    for (int j = 0; j < r->h; j++) for (unsigned i = 0; i < cpp*r->w; i++) {
        if (write) d->px[r->y + j][r->x*cpp + i] = p[j * pitch + i];
        else p[j * pitch + i] = d->px[r->y + j][r->x*cpp + i];
    }
    if (write) d->writes++; else d->reads++;
    return 0;
}
void gfx2_dirty_mark(void *ctx, const struct gfx2_rect *r)
{
    (void)ctx; notes++;
    for (int j = 0; j < r->h; j++) for (int i = 0; i < r->w; i++) dirty[r->y + j][r->x + i] = 1;
}
static const struct native_ops ops = {.check_native=check_native, .rows = rows};
static struct draw d0, d1;
static void reset(void)
{
    kmemset(dirty, 0, sizeof(dirty)); notes = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { d0.px[y][x] = (u8)(100 + y * W + x); d1.px[y][x] = 0; }
    d0.reads = d0.writes = d1.reads = d1.writes = 0;
}
static int count_dirty(void) { int n = 0; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) n += dirty[y][x]; return n; }
static int issue(GFX2_Op op)
{
    u32 done, fence, how;
    if (gfx2_check_actual(0,1,&op,&how) || how!=GFX2_HOW_SW) return 1;
    return gfx2_submit(0,&op,1,1,&done,&fence) || done!=1 || fence || live;
}

static int rejects_color(GFX2_Op op)
{
    u32 done=99, fence=99, how=99;
    int query=gfx2_check_actual(0,1,&op,&how);
    int submit=gfx2_submit(0,&op,1,1,&done,&fence);
    return query==OS32_ERR_INVAL && how==99 && submit==OS32_ERR_INVAL &&
           !done && !fence && !live && !d0.reads && !d0.writes && !notes;
}

/* Compare each complete pitched image, including holes and untouched rows. */
static int compare(u32 fmt, unsigned bytes)
{
    u8 image[H][4*W], expected[H][4*W], result[H][4*W];
    static const u8 mask[8]={0x81,0x42,0x24,0x18};
    cpp=bytes;
    for (unsigned i=0; i<sizeof(image); ++i) ((u8 *)image)[i]=13*i+7;
    kmemset(expected,0x55,sizeof(expected));
    kmemset(d0.px,0x55,sizeof(d0.px));
    struct gfx2_surf *d=&gfx2_surfs[1], *s=&gfx2_surfs[3], *ref=&gfx2_surfs[4];
    d->fmt=fmt;
    d->pitch=W*cpp;
    d->bytes=H*d->pitch;
    *s=*d; s->role=0; s->sid=3; s->kva=(u8 *)image; s->pitch=sizeof(image[0]); s->bytes=sizeof(image);
    *ref=*s; ref->sid=4; ref->kva=(u8 *)expected;
    struct gfx2_binding *b=&gfx2_adapters[0].head[0].binding;
    b->screen.transfer_fmt=b->screen.display_fmt=fmt;
    GFX2_Op ops[]={
        {.op=GFX2_OP_HOSTDATA,.dw=10,.dh=4,.pitch=sizeof(image[0]),.data=(uptr)image},
        {.op=GFX2_OP_FILL,.dx=2,.dw=4,.dh=2,.fg.v=0x6789abcd,.rop=GFX2_ROP_PATCOPY},
        {.op=GFX2_OP_MONO,.dx=-1,.dw=8,.dh=3,.pitch=1,.data=(uptr)mask,.fg.v=0x1234,.bg.v=5},
        {.op=GFX2_OP_COPY,.src=3,.dx=3,.dy=2,.sw=5,.sh=3,.dw=5,.dh=3,.rop=GFX2_ROP_SRCCOPY},
        {.op=GFX2_OP_ROP4,.src=3,.dx=2,.sw=6,.sh=3,.dw=6,.dh=3,.rop=0x55cc,.data=(uptr)mask,.pitch=1},
        {.op=GFX2_OP_ALPHA,.src=3,.sw=8,.sh=3,.dw=5,.dh=4,.fg.x=123},
        {.op=GFX2_OP_LINE,.dx=1,.dy=1,.sx=14,.sy=6,.rop=0x55},
        {.op=GFX2_OP_STRETCH,.src=1,.dx=2,.dy=1,.sw=9,.sh=4,.dw=7,.dh=6,
         .rop=GFX2_ROP_SRCCOPY,.flags=GFX2_F_FILTER},
        {.op=GFX2_OP_SET_PATTERN,.data=(uptr)mask,.fg.v=0xabcdef,.bg.x=GFX2_CX_TRANSPARENT},
        {.op=GFX2_OP_FILL,.dw=10,.dh=4,.rop=GFX2_ROP_PATCOPY,.flags=GFX2_F_PAT}
    };
    for (unsigned i=0; i<sizeof(ops)/sizeof(ops[0]); ++i) {
        unsigned n=ops[i].op==GFX2_OP_SET_PATTERN ? 2 : 1;
        GFX2_Op *op=&ops[i+n-1];
        for (unsigned sid=1; sid<=4; sid+=3) {
            op->dst=sid;
            if (op->src==1) op->src=sid;
            u32 done, fence;
            if (gfx2_submit(0,&ops[i],n,1,&done,&fence) || done!=n || fence || live) return 15;
        }
        kmemset(result,0x55,sizeof(result));
        if (issue((GFX2_Op){.op=GFX2_OP_READBACK,.src=1,.sw=W,.sh=H,
                    .pitch=sizeof(result[0]),.data=(uptr)result})) return 15;
        for (unsigned j=0; j<sizeof(result); ++j)
            if (((u8 *)expected)[j]!=((u8 *)result)[j]) return 15;
        i+=n-1;
    }
    return 0;
}

int probe(void)
{
    static const GfxMode mode={.width=640,.height=480,.format=GFX2_FMT_INDEX8};
    trident.modes=&mode; trident.mode_count=1;
    struct gfx2_adapter *a=&gfx2_adapters[0];
    *a=(struct gfx2_adapter){.flags=GFX2_AF_ACTIVE,.be=&backend,.v1=&trident,.heads=2,
        .gen=1,.provider=display_provider_for(&trident)};
    for (unsigned i=0; i<2; ++i) {
        a->head[i].binding=(struct gfx2_binding){.ops=&ops,.screen={.ctx=i ? &d1 : &d0,
            .display_fmt=GFX2_FMT_INDEX8,.transfer_fmt=GFX2_FMT_INDEX8}};
        gfx2_surfs[i+1]=(struct gfx2_surf){.sid=i+1,.state=GFX2_ST_IDLE,.owner=app.owner,
            .role=GFX2_ROLE_DRAW,.head=i,.fmt=GFX2_FMT_INDEX8,.w=W,.h=H,.pitch=W,
            .bytes=W*H,.pool=GFX2_POOL_SYSMEM};
    }
    struct gfx2_surf *ss=&gfx2_surfs[3];
    /* INDEX8 MONO: only a transparent background may exceed 255. */
    reset();
    static const u8 bits[2] = {0xa0, 0x50};
    GFX2_Op op = {.op = GFX2_OP_MONO, .dst=1, .data=(uptr)bits, .pitch=1, .dx = 2, .dy = 1, .dw = 8, .dh = 2, .fg = {256, 0}, .bg = {0, GFX2_CX_TRANSPARENT}};
    if (!rejects_color(op)) return 17;
    op.fg.v=200; op.bg.v=256; op.bg.x=0;
    if (!rejects_color(op)) return 18;
    /* A: one background read and one band write, four dirty runs */
    op.bg.x=GFX2_CX_TRANSPARENT;
    if (issue(op)) return 2;
    if (d0.px[1][2] != 200 || d0.px[1][4] != 200 || d0.px[1][3] != 100 + W + 3 || d0.px[2][2] != 100 + 2 * W + 2 ||
        count_dirty() != 4 || !dirty[1][2] || !dirty[1][4] || !dirty[2][3] || !dirty[2][5] ||
        d0.px[2][3] != 200 || d0.px[2][5] != 200 || notes != 4 || d0.writes != 1 || d0.reads != 1) return 3;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int set = (y == 1 && (x == 2 || x == 4)) || (y == 2 && (x == 3 || x == 5));
        if (dirty[y][x] != set || d0.px[y][x] != (set ? 200 : 100 + y*W + x)) return 3;
    }
    /* B: all transparent */
    reset();
    u8 before[H][W*4]; kmemcpy(before, d0.px, sizeof(before));
    static const u8 zero[2] = {0, 0};
    op.data = (uptr)zero;
    if (issue(op) || notes || count_dirty() || d0.writes != 1 || d0.reads != 1 ||
        memcmp(before, d0.px, sizeof(before))) return 4;
    /* opaque MONO: dense, one notification */
    reset(); op.bg.x = 0; op.bg.v = 9; op.data = (uptr)bits;
    if (issue(op) || notes != 1 || count_dirty() != 16 || d0.px[1][3] != 9 || d0.px[1][2] != 200) return 5;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int inside = y >= 1 && y <= 2 && x >= 2 && x < 10;
        int value = 100 + y*W + x;
        if (inside) value = bits[y-1] & (0x80u >> (x-2)) ? 200 : 9;
        if (dirty[y][x] != inside || d0.px[y][x] != value) return 5;
    }
    /* FILL */
    reset(); op = (GFX2_Op){.op = GFX2_OP_FILL, .dst=1, .rop = GFX2_ROP_PATCOPY, .dx = 0, .dy = 0, .dw = 3, .dh = 2, .fg = {256, 0}};
    if (!rejects_color(op)) return 19;
    op.fg.v=255;
    if (issue(op) || d0.px[1][2] != 255 || count_dirty() != 6 || notes != 1) return 6;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int filled = x < 3 && y < 2;
        if (dirty[y][x] != filled || d0.px[y][x] != (filled ? 255 : 100 + y*W + x)) return 6;
    }
    op.rop = 0x55;
    if (issue(op) || d0.px[1][2]) return 7;
    /* C: keyed COPY S -> D, S pitch 7 */
    reset();
    static u8 sp[3 * 7] = {7, 9, 7, 9, 0xee, 0xee, 0xee,  9, 7, 7, 9, 0xee, 0xee, 0xee,  7, 7, 7, 7, 0xee, 0xee, 0xee};
    d0.px[2][6] = 9;
    *ss = (struct gfx2_surf){.sid=3,.owner=app.owner,.state=GFX2_ST_IDLE,.fmt = GFX2_FMT_INDEX8, .pool = GFX2_POOL_SYSMEM, .kva = sp, .pitch = 7, .w = 4, .h = 3};
    op = (GFX2_Op){.op = GFX2_OP_COPY, .src=3, .dst=1, .rop = GFX2_ROP_SRCCOPY, .flags = GFX2_F_SRCKEY, .dx = 5, .dy = 2, .dw = 4, .dh = 3, .sw = 4, .sh = 3, .skey = {7, 7}};
    if (issue(op)) return 8;
    if (d0.px[2][6] != 9 || d0.px[2][8] != 9 || d0.px[2][5] != 100 + 2 * W + 5 || d0.px[3][5] != 9 || d0.px[3][8] != 9 ||
        d0.px[3][6] != 100 + 3 * W + 6 || count_dirty() != 4 || notes != 4 || d0.writes != 4 || d0.px[4][5] != 100 + 4 * W + 5) return 9;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int copied = x >= 5 && x < 9 && y >= 2 && y < 5 && sp[(y-2)*7+x-5] != 7;
        if (dirty[y][x] != copied || d0.px[y][x] != (copied ? 9 : 100+y*W+x)) return 9;
    }
    /* D: D -> S, different pitch, no D notification */
    reset();
    static u8 dp[2 * 11]; kmemset(dp, 0xcc, sizeof(dp));
    *ss = (struct gfx2_surf){.sid=3,.owner=app.owner,.state=GFX2_ST_IDLE,.fmt = GFX2_FMT_INDEX8, .pool = GFX2_POOL_SYSMEM, .kva = dp, .pitch = 11, .w = 4, .h = 2};
    op = (GFX2_Op){.op = GFX2_OP_COPY, .src=1, .dst=3, .rop = GFX2_ROP_SRCCOPY, .dx = 1, .dy = 0, .dw = 3, .dh = 2, .sx = 4, .sy = 5, .sw = 3, .sh = 2};
    if (issue(op)) return 10;
    if (dp[0] != 0xcc || dp[1] != 100 + 5 * W + 4 || dp[3] != 100 + 5 * W + 6 || dp[4] != 0xcc || dp[11 + 1] != 100 + 6 * W + 4 ||
        dp[11 + 4] != 0xcc || notes || d0.writes || d0.reads != 1) return 11;
    for (unsigned i = 0; i < sizeof(dp); i++) {
        unsigned x = i % 11, y = i / 11;
        if (dp[i] != (x >= 1 && x <= 3 ? d0.px[5+y][3+x] : 0xcc)) return 11;
    }
    /* E: overlapping D -> D right-down with key holes */
    reset();
    kmemcpy(before, d0.px, sizeof(before));
    before[1][2] = d0.px[1][2] = 7; before[2][3] = d0.px[2][3] = 7;
    op = (GFX2_Op){.op = GFX2_OP_COPY, .src=1, .dst=1, .rop = GFX2_ROP_SRCCOPY, .flags = GFX2_F_SRCKEY, .dx = 2, .dy = 2, .dw = 5, .dh = 4, .sx = 1, .sy = 1, .sw = 5, .sh = 4, .skey = {7, 7}};
    if (issue(op)) return 12;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int in = x >= 2 && x < 7 && y >= 2 && y < 6;
        u8 s = in ? before[y - 1][x - 1] : 0;
        u8 want = in && s != 7 ? s : before[y][x];
        if (d0.px[y][x] != want || dirty[y][x] != (in && s != 7)) return 13;
    }
    /* F: D(head0) -> D(head1), DSTKEY */
    reset(); d1.px[0][1] = 5;
    op = (GFX2_Op){.op = GFX2_OP_COPY, .src=1, .dst=2, .rop = GFX2_ROP_SRCCOPY, .flags = GFX2_F_DSTKEY, .dx = 0, .dy = 0, .dw = 3, .dh = 1, .sx = 0, .sy = 0, .sw = 3, .sh = 1, .dkey = {5, 5}};
    if (issue(op) || d1.px[0][1] != 101 || d1.px[0][0] || d1.px[0][2] || count_dirty() != 1 || d0.writes) return 14;
    u32 how=99;
    op.sw=2;
    if (gfx2_check_actual(0,1,&op,&how)!=OS32_ERR_INVAL || how!=99) return 16;
    if (compare(GFX2_FMT_RGB565,2) || compare(GFX2_FMT_XRGB8888,4)) return 15;
    return 0;
}
