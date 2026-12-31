#include "../media_int.h"
#include "pvmp4audiodecoder_api.h"

typedef struct {
    tPVMP4AudioDecoderExternal ext;
    int mute, raw;
    u32 mem[];
} Aac;

static int decoder_open(Media *m, MStream *s, void **d)
{
    static const char *const types[] = {"AAC", "AAC Main", "AAC", "AAC SSR", "AAC LTP"};
    static const char *const channels[] = {"AAC 3ch", "AAC 4ch", "AAC 5ch", "AAC 5.1ch", "AAC 7.1ch"};

    const u8 *p = s->extra;
    char *name = m->info.a_name;
    strcpy(name, "AAC");
    if (s->extra_len < 2) return OS32_ERR_NOSYS;
    u32 type = p[0] >> 3, rate = ((p[0] & 7) << 1) | (p[1] >> 7);
    u32 ch = (p[1] >> 3) & 15;
    if (rate >= 12 || !ch || ch > 7) return OS32_ERR_NOSYS;
    if (type != 2 && type != 5 && type != 29) {
        if (type <= 4) strcpy(name, types[type]);
        return OS32_ERR_NOSYS;
    }
    s->hz = aac_rates[rate];
    s->ch = ch == 7 ? 8 : ch;
    if (ch > 2) {
        strcpy(name, channels[ch - 3]);
        return OS32_ERR_NOSYS;
    }

    Aac *a = calloc(1, sizeof(*a) + PVMP4AudioDecoderGetMemRequirements());
    if (!a) return OS32_ERR_NOSPC;
    tPVMP4AudioDecoderExternal *e = &a->ext;
    e->outputFormat = OUTPUTFORMAT_16PCM_INTERLEAVED;
    e->desiredChannels = ch;
    PVMP4AudioDecoderInitLibrary(e, a->mem);
    e->pInputBuffer = (u8 *)p;
    e->inputBufferCurrentLength = s->extra_len;
    if (PVMP4AudioDecoderConfig(e, a->mem)) {
        free(a);
        return OS32_ERR_NOSYS;
    }
    if (type != 2) strcpy(name, "HE-AAC");
    a->raw = s->cut == 3;
    *d = a;
    return 0;
}

static int audio(void *d, const u8 *p, u32 n, int eof, MPcmOut *o)
{
    Aac *a = d;
    tPVMP4AudioDecoderExternal *e = &a->ext;
    Adts h = {.size = n}, next;
    int other = 0;
    o->le = 0;
    if (!a->raw) {
        if (n < 7) return eof ? n : 0;
        if (!adts_header(p, n, &h)) {
            u32 at = adts_sync(p, n, &h);
            if (at < n || eof) return at;
            /* 最大の枠と次の頭が窓をまたぐ分だけ残す。 */
            return n > 8191 + 7 ? n - (8191 + 7) : 0;
        }
        if (h.size > n) return eof ? n : 0;
        if (n - h.size < 7 && !eof) return 0;
        if (n - h.size >= 7 && !adts_header(p + h.size, n - h.size, &next)) return h.size;
        /* 放送で ch・Hz が変わった区間は、時計が止まらないように無音で数える。 */
        other = h.rate >= 12 || aac_rates[h.rate] != o->hz * o->skip || h.ch != o->ch;
    }

    s16 *dst = o->pcm + o->frames * o->ch;
    e->pInputBuffer = (u8 *)p + h.head;
    e->inputBufferCurrentLength = h.size - h.head;
    e->inputBufferUsedLength = e->remainderBits = 0;
    e->pOutputBuffer = dst;
    e->pOutputBuffer_plus = dst + 2048;
    memset(dst, 0, 1024 * o->ch * sizeof(*dst));
    int failed = other || PVMP4AudioDecodeFrame(e, a->mem);
    if (failed) PVMP4AudioDecoderResetBuffer(a->mem);
    if (failed || a->mute) memset(dst, 0, 1024 * o->ch * sizeof(*dst));
    a->mute = 0;
    o->frames += aout_reduce(dst, 1024, o->ch, o->skip);
    return h.size;
}

static void flush(void *d)
{
    Aac *a = d;
    PVMP4AudioDecoderResetBuffer(a->mem);
    a->mute = 1;
}

const MDecoder md_aac = {.codec = MC_AAC, .open = decoder_open, .audio = audio,
                         .flush = flush, .close = free};
