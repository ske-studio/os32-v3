#include "media_int.h"
#include <stddef.h>
#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"

typedef struct {
    plm_video_t *video;
    plm_buffer_t *buf;
    MFrame frame;
    s64 pts[4];
    int count, end;
} Plm;

static int plm_start(Media *m, MStream *s, void **out)
{
    (void)m;
    (void)s;
    Plm *d = calloc(1, sizeof(*d));
    if (!d) return OS32_ERR_NOSPC;
    d->buf = plm_buffer_create_with_capacity(65536);
    d->video = plm_video_create_with_buffer(d->buf, 1);
    *out = d;
    return 0;
}

static int put(void *ctx, const MUnit *u)
{
    Plm *d = ctx;
    if (!u) {
        /* Keep 23 lookahead bits past the last slice. */
        static u8 tail[] = {0,0,1,0xb7,0,0,0,0};
        plm_buffer_write(d->buf, tail, sizeof(tail));
        plm_buffer_signal_end(d->buf);
        d->end = 1;
        return 0;
    }
    if (d->count == 4) return OS32_ERR_IO;
    plm_buffer_write(d->buf, (u8 *)u->p, u->n);
    int i = d->count++;
    while (i && d->pts[i-1] > u->pts) {
        d->pts[i] = d->pts[i-1];
        i--;
    }
    d->pts[i] = u->pts;
    return 0;
}

static int get(void *ctx, MFrame **out)
{
    Plm *d = ctx;
    plm_frame_t *f = plm_video_decode(d->video);
    /* A trailing B picture leaves the final reference pending. */
    if (!f && d->end && d->video->has_reference_frame) {
        d->video->has_reference_frame = 0;
        f = &d->video->frame_backward;
    }
    if (!f || !d->count) return 0;
    d->frame = (MFrame){{f->y.data, f->cb.data, f->cr.data},
                        {f->y.width, f->cb.width, f->cr.width}, d->pts[0]};
    memmove(d->pts, d->pts + 1, --d->count * sizeof(s64));
    *out = &d->frame;
    return 1;
}

static void flush(void *ctx)
{
    Plm *d = ctx;
    plm_video_rewind(d->video);
    d->count = d->end = 0;
}

static void close_plm(void *ctx)
{
    Plm *d = ctx;
    plm_video_destroy(d->video);
    free(d);
}

const MDecoder md_plm = {
    .codec = MC_MPEG1, .video = 1, .open = plm_start, .put = put,
    .get = get, .flush = flush, .close = close_plm
};

#include "mpv_vlc.h"

const MpvNode *mpv_plm_tree(int id)
{
    _Static_assert(sizeof(MpvNode) == sizeof(plm_vlc_t) &&
                   sizeof(MpvNode) == sizeof(plm_vlc_uint_t), "PLM node");
    static const void *const tree[] = {
        PLM_VIDEO_MACROBLOCK_ADDRESS_INCREMENT, PLM_VIDEO_MACROBLOCK_TYPE_INTRA,
        PLM_VIDEO_MACROBLOCK_TYPE_PREDICTIVE, PLM_VIDEO_MACROBLOCK_TYPE_B,
        PLM_VIDEO_CODE_BLOCK_PATTERN, PLM_VIDEO_MOTION, PLM_VIDEO_DCT_COEFF,
        NULL, PLM_VIDEO_ZIG_ZAG, PLM_VIDEO_INTRA_QUANT_MATRIX
    };
    return tree[id];
}
