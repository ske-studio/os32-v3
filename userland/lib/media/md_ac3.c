#include "media_int.h"
#include "ac3.h"

static int decoder_open(Media *m, MStream *s, void **d)
{
    *d = ac3_new();
    return *d ? 0 : OS32_ERR_NOSPC;
}

static int audio(void *d, const u8 *p, u32 n, int eof, MPcmOut *o)
{
    u32 used = 0;
    o->le = 0;
    while (used < n) {
        const u8 *q = p + used;
        u32 left = n - used;
        Ac3Hdr h;
        int found = ac3_header(q, left, &h);
        if (left < 8 || (found && left < h.size + 2)) {
            if (!eof) break;
            if (!found || left < h.size) return n;
        } else if (!found || q[h.size] != 0x0b || q[h.size + 1] != 0x77) {
            used++;
            continue;
        }
        if (h.bsid <= 8 && h.hz == o->hz && (o->ch == 2 || h.acmod == 1)) {
            s16 *dst = o->pcm + o->frames * o->ch;
            if (ac3_frame(d, q, h.size, dst, o->ch) < 0) {
                memset(dst, 0, 1536 * o->ch * sizeof(*dst));
                ac3_reset(d);
            }
            o->frames += 1536;
            return used + h.size;   /* 1 枠ずつ戻り、間に sndl_pump を通す */
        }
        used += h.size;
    }
    return used;
}

static void flush(void *d)
{
    ac3_reset(d);
}

static void decoder_close(void *d)
{
    ac3_free(d);
}

const MDecoder md_ac3 = {.codec = MC_AC3, .open = decoder_open, .audio = audio,
                         .flush = flush, .close = decoder_close};
