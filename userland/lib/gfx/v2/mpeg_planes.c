#include "mpeg_int.h"
#include "os32_gfx2_3d.h"

extern KernelAPI *kapi;

enum { MAP, RESY, RESC };
static struct {
    u32 a, ag, w, h;
    GFX2_VideoRef ref[3];
    u8 no;
} cache;

static void release_planes(void)
{
    for (int i = 2; i >= 0; --i) {
        GFX2_VideoRef *r = &cache.ref[i];
        if (!r->sid) continue;
        u32 gone;
        kapi->gfx2_surface_free_ref(cache.a, cache.ag, r->sid, r->gen, &gone);
        *r = (GFX2_VideoRef){0};
    }
}

static int prepare(GX *g, u32 w, u32 h, u32 refs)
{
    if (cache.a != g->a || cache.ag != g->ag || cache.w != w || cache.h != h) {
        release_planes();
        cache.a = g->a;
        cache.ag = g->ag;
        cache.w = w;
        cache.h = h;
        cache.no = 0;
    }
    if (cache.no & (1u << refs)) return OS32_ERR_NOSYS;
    if (cache.ref[MAP].sid) return 0;
    for (int i = 0; i < 3; ++i) {
        u32 sid;
        GFX2_SurfaceDesc d;
        if (kapi->gfx2_surface_create(g->a, i == MAP ? w/16 : i == RESY ? w : w/2,
                i == RESC ? h/2 : h, i == RESY ? GFX2_FMT_RGB565 : GFX2_FMT_ARGB8888,
                GFX2_POOL_VRAM, GFX2_USE_TEXTURE, &sid) < 0) goto failed;
        if (kapi->gfx2_surface_desc(sid, &d) < 0) {
            kapi->gfx2_surface_free(sid);
            goto failed;
        }
        cache.ref[i] = (GFX2_VideoRef){sid, d.gen};
    }
    return 0;
failed:
    release_planes();
    cache.no = 7;
    return OS32_ERR_NOSYS;
}

static int inside(int origin, int delta, int size, int limit)
{
    int start = origin + (delta & ~1) / 2;
    return start >= 0 && start + size + (delta & 1) <= limit;
}

/* 同じ参照を両口で読む絵では tap の順を保つ。 */
static int sources(GFX2_MpegPicture *pic, const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n, int *both)
{
    unsigned used = 0, duplicate = 0;
    for (u32 j = 0; j < n; ++j) {
        const GFX2_MpegItem *c = &mb[j];
        int split = c->pred == GFX2_MPEG_PRED_SPLIT16X8;
        int field = c->pred != GFX2_MPEG_PRED_FRAME;
        int rows = field && !head->picture ? 8 : 16;
        for (u32 k = 0; k < mpeg_parts(head, c); ++k) {
            const GFX2_MpegTap *t = c->tap[k];
            if (t[0].ref == t[1].ref) duplicate = 1;
            for (int i = 0; i < 2 && t[i].ref; ++i) {
                used |= t[i].ref;
                if (!inside(16*c->mbx, t[i].dx, 16, head->dst.w) ||
                    !inside(rows*c->mby + (split ? 8*k : 0), t[i].dy,
                            split ? 8 : rows, head->dst.h >> field)) return OS32_ERR_NOSYS;
            }
        }
    }
    *both = used == 3;
    if (duplicate && used == 3) return OS32_ERR_NOSYS;
    for (int i = 0; i < 2; ++i)
        if (used & (1u << i)) pic->src[pic->refs++] = head->src[i];
    if (duplicate) pic->src[pic->refs++] = pic->src[0];
    return 0;
}

static void put(u32 *dst, u32 value)
{
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    value = __builtin_bswap32(value);
#endif
    *dst = value;
}

struct plane {
    u32 *data;
    u32 stride;
};

static void write_map(struct plane map, const GFX2_MpegHead *head, const GFX2_MpegItem *c, int both)
{
    u32 band = map.stride * (head->dst.h / 16);
    for (int half = 0; half < 2; ++half) {
        int p = head->picture ? head->picture - 1 : half;
        u32 row = head->picture ? 2*c->mby + half : c->mby;
        const GFX2_MpegTap *t = c->tap[mpeg_parts(head, c) == 2 ? half : 0];
        for (int chroma = 0; chroma < 2; ++chroma) {
            for (int slot = 0; slot < 2; ++slot) {
                u32 *a = map.data + row*map.stride + c->mbx +
                         (8*chroma + 4*p + 2*slot)*band;
                int ix = 0, offset = 1-p;
                u32 b = !slot && c->cbp ? 1u << 24 : 0;
                if (c->pred) {
                    int i = both ? (t[0].ref != (u32)slot+1) : slot;
                    if (t[i].ref) {
                        int dx = chroma ? t[i].dx/2 : t[i].dx;
                        int dy = chroma ? t[i].dy/2 : t[i].dy;
                        int frame = c->pred == GFX2_MPEG_PRED_FRAME;
                        ix = (dx & ~1)/2;
                        offset = frame ? p + (dy & ~1)/2 : (dy & ~1) + (int)t[i].parity;
                        b |= ((t[1].ref ? 1u : 2u) << 16) |
                             ((dy & 1) << (frame ? 8 : 9)) | (dx & 1);
                    }
                }
                put(a, ((u32)(offset+4096) << 16) | (ix+4096));
                put(a+band, b);
            }
        }
    }
}

static const u32 *write_residual(struct plane planes[3], const GFX2_MpegHead *head, const GFX2_MpegItem *c, const u32 *level)
{
    for (unsigned b = 0; b <= 4; b += 2) {
        int color = b == 4;
        struct plane r = planes[color ? RESC : RESY];
        static const short zero[64];
        short block[2][64];
        const short *row[2] = {zero, zero};
        for (int k = 0; k < 2; ++k)
            if (c->cbp & (32u >> (b+k))) {
                mpeg_residual(head, c, b+k, level, block[k]);
                level += c->n[b+k];
                row[k] = block[k];
            }
        u32 y0 = (color ? 8 : 16)*c->mby;
        for (u32 j = 0; j < 8; ++j) {
            u32 y = y0 + (color ? 0 : b/2*8) + j;
            if (head->picture) y = 2*y + head->picture - 1;
            else if (!color && c->dct) y = y0 + 2*j + b/2;
            u32 *out = r.data + y*r.stride + 8*c->mbx;
            const short *left = row[0] + j*8, *right = row[1] + j*8;
            for (int x = 0; x < 8; ++x) {
                const short *half = x < 4 ? left : right;
                int i = (x & 3)*2;
                u32 lo = (color ? left[x] : half[i]) + 256;
                u32 hi = (color ? right[x] : half[i+1]) + 256;
                put(out++, lo | (hi << 16));
            }
        }
    }
    return level;
}

int mpeg_planes(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n, const u32 *level)
{
    GFX2_Caps caps;
    int rc = GX_CALL(g, caps, g->a, &caps, sizeof(caps));
    if (rc < 0) return rc;
    if (!caps.ps_version || head->dst.w > 4096 || head->dst.h > 4096)
        return OS32_ERR_NOSYS;
    struct {
        GFX2_ExtList list;
        GFX2_MpegPicture pic;
    } cmd = {
        .list = {{GFX2_EXT_LIST, sizeof(cmd)}, 1},
        .pic = {.h={GFX2_EXT_MPEG_PICTURE, sizeof(GFX2_MpegPicture)},
                .dst=head->dst, .picture=head->picture}
    };
    GFX2_MpegPicture *pic = &cmd.pic;
    int both;
    rc = sources(pic, head, mb, n, &both);
    if (rc) return rc;
    rc = prepare(g, pic->dst.w, pic->dst.h, pic->refs);
    if (rc) return rc;
    pic->map = cache.ref[MAP];
    pic->res_y = cache.ref[RESY];
    pic->res_c = cache.ref[RESC];
    rc = GX_CALL(g, extended, g->a, g->ag, &cmd.list.h);
    if (rc == GFX2_HOW_NOSUPPORT) {
        release_planes();
        cache.no |= 1u << pic->refs;
        return OS32_ERR_NOSYS;
    }
    if (rc < 0) return rc;

    struct plane planes[3];
    int count = 0;
    for (; count < 3; ++count) {
        void *va;
        u32 pitch;
        rc = GX_CALL(g, lock, cache.ref[count].sid, GFX2_LOCK_DISCARD, &va, &pitch);
        if (rc < 0) break;
        planes[count] = (struct plane){va, pitch/4};
    }
    if (count == 3) {
        for (u32 i = 0; i < n; ++i) {
            write_map(planes[MAP], head, &mb[i], both);
            if (mb[i].cbp) level = write_residual(planes, head, &mb[i], level);
        }
    }
    while (count) {
        --count;
        (void)GX_CALL(g, unlock, cache.ref[count].sid);
    }
    if (rc < 0) return rc;
    cmd.list.check = 0;
    return GX_CALL(g, extended, g->a, g->ag, &cmd.list.h);
}
