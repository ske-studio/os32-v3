#include "sndl.h"
#include "media/media_int.h"
#include "mpeg_int.h"
#include "os32_media.h"
#include "os32_gfx2_video.h"
#include "os32_gfx2_ext2d.h"
#include "os32_cpu.h"
#include "os32_gfx2_3d.h"
#include "../fail.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char file[17u << 20];
static u32 reads, size, offset, caps = OS32_CPU_FPU | OS32_CPU_MMX;

unsigned long os32_cpu_caps(void) { return caps; }

static int stat_file(const char *path, OS32_Stat64 *st, u32 len)
{
    *st = (OS32_Stat64){.st_size_lo = size};
    return 0;
}

static int open_file(const char *path, int mode) { return 3; }
static void close_file(int fd) { FAIL_IF(fd != 3, "close"); }

static int seek_file(int fd, const OS32_Off64 *pos, int whence, OS32_Off64 *out)
{
    offset = pos->lo;
    *out = *pos;
    return 0;
}

static int read_file(int fd, void *dst, u32 n)
{
    reads++;
    FAIL_IF(n > 32768 || offset + n > size, "read bounds");
    memcpy(dst, file + offset, n);
    offset += n;
    return n;
}

static KernelAPI api = {.sys_open = open_file, .sys_close = close_file, .sys_stat64 = stat_file,
                        .sys_lseek64 = seek_file, .sys_read = read_file};
KernelAPI *kapi = &api;

static struct { const void *pcm; u32 bytes; } queue[512];
static u32 played_frames;
static u32 submitted, played, returned, channels, frame;
static int running, paused;
#include "../../../../userland/cmds/mplay/mplay.h"
static int cue_media(const char *, unsigned long, Source *);
#define src_media_open cue_media
#define main mplay_main
#include "../../../../userland/cmds/mplay/mplay.c"
#undef main
#undef src_media_open

/* 引数の誤りは音の初期化より前に返る。 */
int sndl_voice_set(unsigned long voice, unsigned long hz, long volume, long pan) { FAIL("unexpected volume"); }
static const char *notice;
void os32_out(const char *fmt, ...)
{
    if (!notice) return;
    va_list ap;
    va_start(ap, fmt);
    FAIL_IF(strcmp(fmt, "%s") || strcmp(va_arg(ap, const char *), notice), "H264 notice");
    va_end(ap);
    notice = NULL;
}
/* MEDIA_STAGE12_DESIGN §6, §8. 1 data, 2–3 audio, 4–5 external, 6 audio. */
static const char *order, *keys;
static int mixed, back;
int os32_msg_printf(unsigned long id, const char *en, ...) { FAIL("unexpected summary"); }
static char external[16];

int sndl_init(KernelAPI *api)
{
    FAIL_IF(!order, "unexpected init");
    return 0;
}

int cd_open(const char *path, CD **out)
{
    mixed = !strcmp(path, "mix.cue");
    *out = (CD *)&mixed;
    return 0;
}

void cd_close(CD *cd) { external[0] = 0; }

int cd_toc(CD *cd, CD_Toc *toc)
{
    *toc = (CD_Toc){.tracks = 4, .t = {{1, 1, CD_MODE1}, {2, 1, CD_AUDIO},
                                       {3, 1, CD_AUDIO}, {6, 1, CD_AUDIO}}};
    return 0;
}

const char *cd_track_path(CD *cd, unsigned n)
{
    if (!mixed || (n != 4 && n != 5)) return NULL;
    return strcpy(external, n == 4 ? "4.ogg" : "5.bin");
}

static int cue_key(void) { return *keys++; }
static int cue_step(unsigned long *wait) { return *keys ? 0 : 1; }
static int cue_volume(long cb) { return 0; }
static int cue_skip(int dir) { return dir < 0 && !back; }
static void cue_close(void) {}

static int cue_source(Source *s, char id, int previous)
{
    FAIL_IF(!*order || *order++ != id, "cue list");
    back = previous;
    *s = (Source){.step=cue_step, .volume=cue_volume, .skip=cue_skip, .close=cue_close};
    return 0;
}

static int cue_media(const char *path, unsigned long flags, Source *s)
{
    FAIL_IF(strcmp(path, "4.ogg") && strcmp(path, "5.bin"), "cue list");
    return cue_source(s, *path, 1);
}

int src_cd_info(const char *path, unsigned first, unsigned last) { FAIL("unexpected CD"); }
int src_cd_open(const char *path, unsigned first, unsigned last, int repeat, int previous, Source *s)
{
    if (!strcmp(path, "plain.cue")) {
        FAIL_IF(first || last || previous, "cue list");
        return cue_source(s, 'A', previous);
    }
    FAIL_IF(strcmp(path, "mix.cue") || !((first == 2 && last == 3 && !previous) ||
            (first == 6 && last == 6 && previous)), "cue list");
    return cue_source(s, '0' + first, previous);
}

static int cue_test(void)
{
    api.kbd_trygetchar = cue_key;
    order = "245656AA";
    keys = "nnnpnnpp";
    char *all[] = {"mplay", "mix.cue", "plain.cue", "plain.cue"};
    FAIL_IF(mplay_main(4, all, &api) || *order || *keys, "cue list");
    order = "24";
    keys = "";
    char *range[] = {"mplay", "-n", "2-4", "mix.cue"};
    FAIL_IF(mplay_main(4, range, &api) || *order, "cue list");
    return 0;
}

utf8_decode_t utf8_decode(const u8 *src) { FAIL("unexpected title"); }
u8 unicode_to_ank(u32 codepoint) { FAIL("unexpected title"); }

static int ps_scene;
static u32 clock_us, last_pump;
static unsigned attempts, drains, expected_rate = 48000;

int sndl_open(const SND2_Fmt *fmt, u32 period, u32 lead)
{
    static const u32 rates[] = {48000, 44100, 22050, 44100, 22050};
    FAIL_IF(attempts >= 5 || fmt->rate != rates[attempts++] || period != 512 ||
            lead != (fmt->rate == 22050 ? 3 : 7), "device order");
    return fmt->rate == 22050 ? 0 : -1;
}

int sndl_close(u32 how)
{
    FAIL_IF(how != SND2_CLOSE_DRAIN, "drain");
    drains++;
    return 0;
}

int sndl_voice_new(const SND2_Fmt *fmt, unsigned long *voice)
{
    FAIL_IF(fmt->rate != expected_rate || fmt->bits != 16 || fmt->enc != SND2_ENC_S16LE, "format");
    channels = fmt->channels;
    *voice = 1;
    return 0;
}

int sndl_voice_submit(unsigned long voice, const void *pcm, unsigned long bytes,
                      unsigned long flags, unsigned long *id)
{
    FAIL_IF(!bytes || submitted - returned >= 512, "submit");
    FAIL_IF(bytes > 9216 * channels * 2, "sheet capacity");
    queue[submitted % 512].pcm = pcm;
    queue[submitted % 512].bytes = bytes;
    *id = ++submitted;
    return 0;
}

int sndl_voice_play(unsigned long voice)
{
    FAIL_IF(paused || submitted == played, "start");
    running = 1;
    return 0;
}

int sndl_voice_stop(unsigned long voice) { running = 0; return 0; }
int sndl_voice_reset(unsigned long voice) { running = 0; played = submitted; frame = 0; return 0; }
int sndl_voice_delete(unsigned long voice)
{
    FAIL_IF(returned != submitted, "release");
    return 0;
}

int sndl_voice_done(unsigned long voice, unsigned long *id, unsigned long *how)
{
    if (returned == played) return 1;
    *id = ++returned;
    *how = SNDL_PLAYED;
    return 0;
}

int sndl_voice_pos(u32 voice, u32 *id, u32 *pos, u32 *gen)
{
    *id = played < submitted ? played + 1 : 0;
    *pos = frame;
    *gen = 0;
    return 0;
}

int sndl_pump(void)
{
    if (!out_start) return OS32_ERR_INVAL;
    FAIL_IF(paused && running, "pause");
    if (running && played < submitted) {
        /* Video output can pump several times in the same simulated millisecond. */
        if (ps_scene && last_pump == clock_us) return 0;
        last_pump = clock_us;
        frame += ps_scene ? expected_rate / 1000 : 512;
        while (played < submitted) {
            u32 i = played % 512;
            u32 count = queue[i].bytes / (2 * channels);
            if (frame < count) break;
            played_frames += count;
            fwrite(queue[i].pcm, 1, queue[i].bytes, stdout);
            frame -= count;
            played++;
        }
        if (played == submitted) frame = 0;
    }
    return 0;
}

static void seek_test(Media *m, MediaInfo *info, int edges)
{
    unsigned long got, pos, half = info->dur_ms / 2;
    for (int i = 0; i < 40 && !frame; i++)
        FAIL_IF(media_step(m, NULL) < 0, "before seek");
    FAIL_IF(!frame, "not playing");
    if (edges) {
        FAIL_IF(media_pause(m, 1), "pause seek");
        paused = 1;
    }
    unsigned long expected = info->a_codec == MC_ADPCM ? 461 : info->a_codec == MC_FLAC ? 124 : half;
    if (info->a_codec == MC_AC3) {
        half = 500;
        expected = info->a_hz == 44100 ? 487 : 480;
    }
    FAIL_IF(media_seek(m, half, &got) || got != expected ||
            media_pos(m, &pos) || pos != got, "seek");
    if (edges) {
        for (int i = 0; i < 20; i++)
            FAIL_IF(media_step(m, NULL) < 0 || running || media_pos(m, &pos) || pos != got, "paused seek");
        paused = 0;
        FAIL_IF(media_pause(m, 0), "resume seek");
    }
    u32 start = played;
    for (int i = 0; i < 5000; i++) {
        int rc = media_step(m, NULL);
        FAIL_IF(rc < 0, "seek step");
        if (played == start + 1)
            FAIL_IF(media_pos(m, &pos) || pos <= got, "seek clock");
        if (rc != 1) continue;
        FAIL_IF(played == start, "seek empty");
        if (!edges) return;
        FAIL_IF(media_seek(m, 0, &got) || got, "rewind");
        for (int j = 0; j < 5000; j++) {
            rc = media_step(m, NULL);
            FAIL_IF(rc < 0, "replay");
            if (rc == 1) break;
        }
        u32 before = submitted;
        FAIL_IF(rc != 1 || media_seek(m, info->dur_ms + 1, &got) || got != info->dur_ms, "seek end");
        for (int j = 0; j < 5; j++)
            if (media_step(m, NULL) == 1 && submitted == before) return;
        FAIL("past end");
    }
    FAIL("seek timeout");
}

/* MEDIA_STAGE5_DESIGN §8-3. The display is twice the source size, with
   black margins on both sides. Read colors back through the installed palette. */
static u32 palette[256], images, presented, stamp[60];
static int level[60];

static int rgb565, hardware, allocated, active, previous;
static u8 planes[6][48][80];

/* MEDIA_STAGE7_DESIGN §9-3. Twenty I420 frames, separate surface IDs. */
static GX gx = {.api=&api, .a=1, .ag=2};
static u8 decoded[60][64][80], locked[60];
static int short_pool, refuse_video;
static u32 decoded_w, decoded_h;
enum { AV2 = 12, BLIT, FALLBACK, FILM, FILM_LATE, FIELD, CHROMA, SLOW2, GRAY1,
       JOIN, PAUSE_AV, ILACE, FILM32, PAIR, PAIR_HW, MISSING, PRIME, VOB, LPCM, SIX, LOCKED, LATE_LOCK,
       PS_SEEK, RAW_SEEK, JOIN_SEEK, NO_STAMP, JUMP_SEEK, RESET_SEEK, PEAK_SEEK, NO_RATE };
static int created, released, nv12, checks, mode;

static u8 packet[1 << 20];
static int whole, live, started, queued, drain, resets, b_frames, need_output, whole_late, whole_seek;

static int create_packet(u32 a, const GFX2_SurfaceSpec *spec, u32 *sid, GFX2_SurfaceLayout *layout)
{
    FAIL_IF(live || spec->shape != GFX2_SHAPE_BUFFER || spec->pool != GFX2_POOL_SYSMEM ||
            spec->bytes != sizeof(packet), "packet allocation");
    live = 1;
    *sid = 80;
    return 0;
}

static int free_packet(u32 a, u32 ag, u32 sid, u32 gen, u32 *gone)
{
    FAIL_IF(!live || sid != 80 || gen != 1 || started, "packet release");
    live = 0;
    *gone = 1;
    return 0;
}

static int video_decode(u32 a, u32 gen, const GFX2_ExtHeader *cmd)
{
    if (!whole) return OS32_ERR_NOSYS;
    const GFX2_VideoDecode *d = (const GFX2_VideoDecode *)cmd;
    FAIL_IF(cmd->code != GFX2_EXT_VIDEO_DECODE || cmd->bytes != sizeof(*d), "decode header");
    if (d->action == GFX2_VIDEO_START) {
        FAIL_IF(started || d->codec != GFX2_VIDEO_MPEG2, "decode start");
        started = 1;
        return 0;
    }
    FAIL_IF(!started, "decode state");
    switch (d->action) {
    case GFX2_VIDEO_INPUT: {
        FAIL_IF(!live || drain || d->packet.sid != 80 || d->packet.gen != 1 ||
                d->length > sizeof(packet), "decode packet");
        u32 i = start_code(packet, d->length, 0);
        if (!queued) FAIL_IF(i || packet[3] != 0xb3, "sequence header");
        while (i < d->length && packet[i+3]) i = start_code(packet, d->length, i+4);
        FAIL_IF(i + 6 > d->length, "decode picture");
        if (((packet[i+5] >> 3) & 7) == 3) b_frames++;
        FAIL_IF(need_output, "input before output exhausted");
        need_output = 1;
        queued++;
        return 0;
    }
    case GFX2_VIDEO_OUTPUT:
        FAIL_IF(d->dst.p[0].sid < 10 || d->dst.p[0].sid > 67 || (d->dst.p[0].sid-10)%3, "decode destination");
        if (queued <= !drain) {
            need_output = 0;
            return drain ? 2 : 1;
        }
        queued--;
        return 0;
    case GFX2_VIDEO_DRAIN:
        FAIL_IF(need_output, "early drain");
        drain = 1;
        return 0;
    case GFX2_VIDEO_RESET:
        resets++;
        started = queued = drain = need_output = 0;
        return 0;
    default: FAIL("decode action");
    }
}

static int blit(void)
{
    return mode == BLIT || mode == PAIR_HW;
}

static u32 pictures;
static void submission(const GFX2_MpegHead *h, u32 n)
{
    FAIL_IF(h->dst.p[0].sid == h->src[0].p[0].sid ||
            (!h->picture && h->dst.p[0].sid == h->src[1].p[0].sid), "reference slot");
    if (mode >= PAIR) {
        if (mode == PRIME)
            FAIL_IF(h->picture || n != 16, "frame submission");
        else
            FAIL_IF(h->picture != 1 + pictures % 2 || n != 8, "field submission");
        pictures++;
    }
}

int __real_gfx2_mpeg_items(GX *, const GFX2_MpegHead *, const GFX2_MpegItem *, u32, const u32 *);
int __wrap_gfx2_mpeg_items(GX *g, const GFX2_MpegHead *h, const GFX2_MpegItem *it,
                           u32 n, const u32 *l)
{
    if (g == &gx) submission(h, n);
    return __real_gfx2_mpeg_items(g, h, it, n, l);
}

const u32 *__real_mpeg_cpu_run(const GFX2_MpegHead *, const GFX2_MpegItem *, u32, const u32 *);
const u32 *__wrap_mpeg_cpu_run(const GFX2_MpegHead *h, const GFX2_MpegItem *it, u32 n, const u32 *l)
{
    submission(h, n);
    return __real_mpeg_cpu_run(h, it, n, l);
}

/* MEDIA_STAGE12_DESIGN §8. Same order as aac_scenes. */
enum { AVC_SEEK = 155, AVC_LATE, AVC_ZEROS, AVC_EMPTY, AVC_DAMAGE, AVC_CUT,
       AVC_MKV, AVC_HIGH, AVC_HD, TAIL = 98, ONE };
static int avc_index, avc_decoded;
struct storage;
u8 *__real_h264bsdNextOutputPicture(struct storage *, unsigned *, unsigned *, unsigned *);
u8 *__wrap_h264bsdNextOutputPicture(struct storage *st, unsigned *id, unsigned *idr, unsigned *errors)
{
    u8 *p = __real_h264bsdNextOutputPicture(st, id, idr, errors);
    if (p && (ps_scene == AVC_SEEK || ps_scene == AVC_LATE || ps_scene == AVC_MKV))
        FAIL_IF(*errors || (*idr != (avc_decoded++ % 10 == 0)), "H264 seek");
    return p;
}

static s64 shown_pts;
int __real_vout_show(MVout *, int);
int __wrap_vout_show(MVout *v, int slot)
{
    const MPic *f = &v->pq[v->head];
    u32 plane = v->fa[slot].frame.p[0].sid - 10;
    FAIL_IF(plane >= 60 || plane % 3 || locked[plane], "display slot");
    if (mode == GRAY1) {
        u8 gray[64];
        memset(gray, 128, sizeof(gray));
        for (int i = 0; i < 3; i++)
            for (int y = 0; y < (48 >> !!i); y++)
                FAIL_IF(memcmp(decoded[plane+i][y], gray, 64 >> !!i), "MPEG-1 gray pixels");
    }
    if (mode == BLIT) fwrite(&f->pts, sizeof(f->pts), 1, stdout);
    if (ps_scene >= 150) {
        if (ps_scene == 152 || ps_scene == AVC_DAMAGE) { images++; return 0; }
        int crop = ps_scene == 151;
        s64 pts = images < 15 ? images*30000 : 450000 + (images-15)*110000/3;
        if (ps_scene >= AVC_SEEK) {
            int k = avc_index++;
            pts = ps_scene == AVC_MKV ? k*40000 :
                  k < 15 ? k*30000 : 450000 + (k-15)*110000/3;
            if (ps_scene == AVC_ZEROS) FAIL_IF(f->pts != pts, "H264 zeros");
            FAIL_IF(f->pts != pts || decoded[plane+0][0][0] != 64 + 4*k, "H264 seek");
            images++;
            return 0;
        }
        FAIL_IF(f->pts != pts, "H264 stts");
        int y = 40 + 4*images;
        /* Four samples in each stripe, on either side of the crop boundaries. */
        unsigned a, b, cb, cr;
        __builtin_memcpy(&a, decoded[plane+0][0], 4);
        __builtin_memcpy(&b, decoded[plane+0][0] + (crop ? 24 : 32), 4);
        __builtin_memcpy(&cb, decoded[plane+1][0] + (crop ? 12 : 16), 4);
        __builtin_memcpy(&cr, decoded[plane+2][0], 4);
        if (crop) {
            FAIL_IF(decoded[plane+0][28][0] != y+16 ||
                    decoded[plane+1][14][0] != 112 ||
                    decoded[plane+2][14][0] != 144, "H264 crop");
        } else y += 24;
        FAIL_IF(a != y*0x01010101u || b != (y+64)*0x01010101u ||
                cb != 176*0x01010101u || cr != 176*0x01010101u, "H264 crop");
        images++;
        return 0;
    }
    if (mode >= PS_SEEK || ps_scene >= 112) shown_pts = f->pts;
    else if (mode >= PAIR) {
        int k = images + (mode == MISSING && images ? 5 : 0);
        if (mode == PRIME) k %= 2;
        u8 (*y)[80] = decoded[plane];
        for (int p = 0; p < 2; p++) {
            int order = mode == PRIME && images >= 2 ? p ^ 1 : p;
            /* Sample both sides of the field boundary. Frame dual prime
               blends adjacent rows there, so sample inside each stripe. */
            int upper = mode == PRIME ? 4 : 14;
            int lower = mode == PRIME ? 20 : 16;
            for (int i = 0; i < 8; i++) {
                int phase = i + 24 - 2*k - order;
                uint32_t a, b;
                __builtin_memcpy(&a, &y[upper+p][8*i+4], 4);
                __builtin_memcpy(&b, &y[lower+p][8*i+4], 4);
                FAIL_IF(a != (48 + 72*(phase%3))*0x01010101u ||
                        b != (48 + 72*((phase+1)%3))*0x01010101u, "field stripe");
            }
            FAIL_IF(abs(y[40+p][8] - 40 - 6*k) > 4 || y[40+p][40] != 128, "field band");
        }
        stamp[images] = clock_us;
    }
    return __real_vout_show(v, slot);
}

static GX device;

static int coded_height(void)
{
    return mode >= ILACE ? 64 : 48;
}
static int ext_caps(u32 a, u32 gen, u32 code, GFX2_ExtCaps *out)
{
    FAIL_IF(code != GFX2_EXT_MPEG_BLOCK, "MPEG caps");
    out->now_hw = blit() || mode == FALLBACK;
    return 0;
}

int gx_live(GX *g) { return g == &gx || g == &device ? 0 : OS32_ERR_INVAL; }
int gx_sync(GX *g)
{
    /* SLOW2 の 3 行は 1 帯で復元する。 */
    if (mode == SLOW2) {
        clock_us += 500000;
    }
    return gx_live(g);
}

static int adapter_gen(u32 a, u32 *gen)
{
    *gen = 2;
    return a == 1 ? 0 : OS32_ERR_INVAL;
}

static int surface_desc(u32 sid, GFX2_SurfaceDesc *out)
{
    if (live && sid == 80) { *out = (GFX2_SurfaceDesc){.gen = 1}; return 0; }
    if (sid == active || (active && sid == active + 1)) return OS32_ERR_BUSY;
    if (sid < 10 || sid >= 10 + 3 * (nv12 ? nv12 : created)) return OS32_ERR_INVAL;
    if (locked[sid-10]) return OS32_ERR_BUSY;
    int chroma = (sid-10) % 3 != 0;
    *out = (GFX2_SurfaceDesc){.gen=1, .fmt=nv12 && chroma ? GFX2_FMT_RGB565 : GFX2_FMT_INDEX8, .w=(nv12 ? 64 : decoded_w) >> chroma,
                              .h=(nv12 ? coded_height() : decoded_h) >> chroma, .pitch=80, .bytes=sizeof(decoded[0])};
    return 0;
}

int mpeg_run(GX *g, const GFX2_MpegHead *h, const GFX2_MpegItem *it, u32 n, const u32 *l)
{
    if (!blit()) return OS32_ERR_NOSYS;
    /* Emulate the device with the real software decoder on its own mapping. */
    gfx2_mpeg_route(0);
    int rc = gfx2_mpeg_items(&device, h, it, n, l);
    gfx2_mpeg_route(3);
    return rc < 0 ? rc : 0;
}

int gfx2_video_blit(GX *g, GXSurface *dst, const GFX2_VideoBlitArgs *b)
{
    u32 sid = b->f.p[0].sid;
    FAIL_IF(nv12 != 20 || sid < 10 || sid > 67 || (sid-10)%3 || dst != (GXSurface *)&gx ||
            b->op != GFX2_VIDEO_OP_BLIT || b->filter != GFX2_VIDEO_FILTER_BILINEAR ||
            b->src.w != 64 || b->src.h != 48 || b->target.x != 16 ||
            b->target.w != 128 || b->target.h != 96, "blit args");
    if (b->check) {
        checks++;
        return blit() ? GFX2_HOW_HW : OS32_ERR_NOSYS;
    }
    FAIL_IF(!blit() || images >= 30 || presented != images, "blit order");
    level[images++] = decoded[sid-10][40][32];
    return 0;
}

int mpeg_planes(GX *g, const GFX2_MpegHead *h, const GFX2_MpegItem *it, u32 n, const u32 *l)
{
    return OS32_ERR_NOSYS;
}

/* TRIDENT_OVERLAY_DESIGN §8. 36 pixels exercise both MMX and the C tail. */
static int packed_test, probes, sets;

static void test_yuy2(void)
{
    MVout v;
    MStream stream = {.w=36,.h=24,.par_n=8,.par_d=9};
    u8 (*y)[80] = decoded[0], (*cb)[80] = decoded[1], (*cr)[80] = decoded[2];
    packed_test = 1;
    FAIL_IF(vout_open(&v,&gx,&stream) || probes != 3 || sets != 1 || active != 4, "yuy2 open");
    for (int j=0; j<24; ++j) {
        for (int x=0; x<36; x+=2) {
            FAIL_IF(memcmp(planes[0][j]+2*x,(u8[]){16,128,16,128},4), "yuy2 black");
            __builtin_memcpy(y[j]+x,(u8[]){j,x},2);
        }
        memset(cb[j/2],70+j/2,18);
        memset(cr[j/2],180-j/2,18);
    }
    FAIL_IF(vout_show(&v,0) || sets != 2 || active != 6, "yuy2 flip");
    for (int j=0; j<24; ++j)
        for (int x=0; x<36; x+=2)
            FAIL_IF(memcmp(planes[2][j]+2*x,(u8[]){j,70+j/2,x,180-j/2},4), "yuy2 order");
    FAIL_IF(vout_show(&v,0) || sets != 3 || active != 8, "yuy2 third");
    FAIL_IF(vout_show(&v,0) || sets != 4 || active != 4, "yuy2 wrap");
    vout_close(&v);
    FAIL_IF(active || allocated, "yuy2 close");
    FAIL_IF(created != 20 || released != 20, "yuy2 frames");
    created = released = packed_test = 0;
    memset(locked, 0, sizeof(locked));
}

int gfx2_video_create(u32 a, u32 ag, u32 fmt, u32 w, u32 h, u32 pool, GFX2_VideoAllocation *out)
{
    if ((packed_test && pool != GFX2_POOL_SYSMEM) || fmt == GFX2_VIDEO_FMT_YUY2) {
        if (!packed_test && !rgb565) return OS32_ERR_NOSYS;
        FAIL_IF(pool != (fmt == GFX2_VIDEO_FMT_YUY2 ? GFX2_POOL_SYSMEM : GFX2_POOL_VRAM) ||
                allocated >= 3, "overlay pool");
        u32 id = 4 + 2 * allocated++;
        out->frame = (GFX2_VideoFrame){fmt,w,h,{{id,1}}};
        return 0;
    }
    if (pool == GFX2_POOL_SYSMEM) {
        if (short_pool && created == 19) return OS32_ERR_NOSPC;
        decoded_w = packed_test ? 36 : ps_scene == 151 ? 50 : 64;
        decoded_h = packed_test ? 24 : ps_scene == 151 ? 38 : ps_scene >= 150 ? 48 : coded_height();
        FAIL_IF(fmt != GFX2_VIDEO_FMT_I420 || w != decoded_w || h != decoded_h || created >= 20, "I420");
        u32 id = 10 + 3 * created++;
        out->frame = (GFX2_VideoFrame){fmt, w, h, {{id,1},{id+1,1},{id+2,1}}};
        return 0;
    }
    if ((blit() || mode == FALLBACK) && !checks) {
        FAIL_IF(fmt != GFX2_VIDEO_FMT_NV12 || pool != GFX2_POOL_VRAM ||
                w != 64 || h != coded_height() || nv12 >= 20, "NV12");
        u32 id = 10 + 3 * nv12++;
        out->frame = (GFX2_VideoFrame){fmt, w, h, {{id,1},{id+1,1}}};
        return 0;
    }
    if (!rgb565) return OS32_ERR_NOSYS;
    FAIL_IF(w != 64 || h != 48 || pool != GFX2_POOL_VRAM || allocated >= 3, "video allocation");
    u32 sid = 4 + 2 * allocated++;
    out->frame = (GFX2_VideoFrame){fmt, w, h, {{sid,1},{sid+1,1}}};
    return 0;
}

int gfx2_video_free(u32 a, u32 ag, GFX2_VideoAllocation *inout)
{
    if (nv12) {
        FAIL_IF(inout->frame.fmt != GFX2_VIDEO_FMT_NV12, "NV12 release");
        nv12--;
        return 0;
    }
    if (inout->frame.p[0].sid >= 10) {
        for (int i = 0; i < 3; i++) {
            u32 id = inout->frame.p[i].sid;
            FAIL_IF(id < 10 || id > 69 || locked[id-10], "I420 release");
            locked[id-10] = 2;
        }
        released++;
        return 0;
    }
    FAIL_IF(active || !allocated, "overlay release");
    allocated--;
    return 0;
}

static int lock_plane(u32 sid, u32 flags, void **va, u32 *pitch)
{
    if (sid >= 10) {
        GFX2_SurfaceDesc desc;
        int rc = surface_desc(sid, &desc);
        if (rc) return rc;
        locked[sid-10] = 1;
        *pitch = desc.pitch;
        *va = decoded[sid-10];
        return 0;
    }
    FAIL_IF(sid < 4 || sid > 9 || (sid & ~1u) == active || (sid & ~1u) == previous, "overlay lock");
    *pitch = sizeof(planes[0][0]);
    *va = planes[sid-4];
    return 0;
}

static int player_lock(u32 sid, u32 flags, void **va, u32 *pitch)
{
    if (live && sid == 80) { *va = packet; *pitch = 0; return 0; }
    FAIL_IF(blit(), "device surface lock");
    return lock_plane(sid, flags, va, pitch);
}

static int unlock_plane(u32 sid)
{
    if (live && sid == 80) return 0;
    if (sid >= 10) {
        FAIL_IF(sid > 69 || locked[sid-10] != 1, "I420 unlock");
        locked[sid-10] = 0;
    }
    return 0;
}

int gfx2_draw_extended(GX *g, GXSurface *dst, GXSurface *src, GXSurface *aux,
                       const GFX2_ExtHeader *cmd)
{
    if (cmd->code == GFX2_EXT_OVERLAY_OFF) {
        active = previous = 0;
        return 0;
    }
    const GFX2_VideoOverlaySet *set = (const GFX2_VideoOverlaySet *)cmd;
    FAIL_IF(cmd->code != GFX2_EXT_OVERLAY_SET || allocated != 3 ||
            set->target.x != 16 ||
            set->target.w != 128 || set->target.h != 96 || set->key_mode, "overlay set");
    if (packed_test) {
        static const u32 order[] = {GFX2_VIDEO_FMT_NV12,GFX2_VIDEO_FMT_I420,GFX2_VIDEO_FMT_YUY2};
        FAIL_IF(probes > 3 || (probes == 3 && set->check) ||
                set->f.fmt != order[probes < 3 ? probes : 2] ||
                set->filter != (probes < 2 ? GFX2_VIDEO_FILTER_BILINEAR :
                                             GFX2_VIDEO_FILTER_NEAREST), "overlay order");
        if (set->check) return ++probes == 3 ? GFX2_HOW_HW : GFX2_HOW_SW;
        previous = active;
        active = set->f.p[0].sid;
        sets++;
        return 0;
    }
    if (set->f.fmt == GFX2_VIDEO_FMT_YUY2 && set->check) return GFX2_HOW_SW;
    FAIL_IF(set->filter != GFX2_VIDEO_FILTER_BILINEAR, "overlay filter");
    if (set->check)
        return hardware && set->f.fmt == GFX2_VIDEO_FMT_NV12 ? GFX2_HOW_HW : GFX2_HOW_SW;
    int sid = set->f.p[0].sid;
    FAIL_IF(!hardware || images >= 30 || (sid != 4 && sid != 6 && sid != 8) || active == sid, "overlay flip");
    previous = active;
    active = sid;
    const u8 *uv = planes[sid-3][5];
    FAIL_IF(abs(uv[10]-90) > 6 || abs(uv[11]-240) > 6, "NV12 red");
    int sum = 0;
    for (int y = 32; y < 48; y++) {
        unsigned pairs = 0;
        for (int x = 0; x < 64; x += 4) {
            unsigned word;
            __builtin_memcpy(&word, planes[sid-4][y] + x, 4);
            pairs += (word & 0xff00ff) + ((word >> 8) & 0xff00ff);
        }
        sum += (pairs & 0xffff) + (pairs >> 16);
    }
    level[images++] = sum / 1024;
    return 0;
}

static int time_now(u32 *lo, u32 *hi)
{
    *lo = clock_us;
    *hi = 0;
    return 0;
}

static int fit_width, fit_height, fit_layer, fit_max_w, switches;
static const GFX2_ModeInfo modes[] = {
    {.id=1, .w=1024, .h=768}, {.id=2, .w=800, .h=600}
};

static int fit_caps(u32 a, GFX2_Caps *out, u32 bytes)
{
    out->heads = 1;
    out->overlay_max_w = fit_max_w;
    return 0;
}

static int fit_head(u32 a, u32 i, GFX2_HeadInfo *out)
{
    out->attached = 1;
    return 0;
}

static int fit_ext(u32 a, u32 gen, u32 code, GFX2_ExtCaps *out)
{
    out->now_hw = fit_layer && code == GFX2_EXT_OVERLAY_SET;
    return 0;
}

static int fit_count(u32 a, u32 head, u32 fmt)
{
    return fmt == GFX2_FMT_RGB565 ? 2 : 0;
}

static int fit_get(u32 a, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *out)
{
    *out = modes[i];
    return 0;
}

int gfx2_draw_mode_pick(GX *g, const GFX2_ModeWant *want, GFX2_ModeInfo *out)
{
    for (int i = 0; i < 2; i++) {
        if (want->w == modes[i].w && want->h == modes[i].h && want->bpp == 16) {
            *out = modes[i];
            return 0;
        }
    }
    return OS32_ERR_NOSYS;
}

int gfx2_draw_mode(GX *g, u32 id)
{
    switches++;
    fit_width = modes[id-1].w;
    fit_height = modes[id-1].h;
    return 0;
}

int gfx2_draw_enter(u32 mode, GX **g)
{
    FAIL_IF(!fit_width, "unexpected display");
    *g = &gx;
    return 0;
}
int gfx2_draw_close(GX *g) { FAIL("unexpected close"); }
int gfx2_draw_screen(GX *g, GXSurface **s) { *s = (GXSurface *)g; return 0; }
int gfx2_draw_screen_info(GX *g, int *w, int *h, u32 *colors)
{
    if (!w || !h || !colors) return OS32_ERR_INVAL;
    *w = fit_width ? fit_width : 160;
    *h = fit_height ? fit_height : 96;
    *colors = rgb565 ? 0 : 256;
    return 0;
}

int gfx2_draw_ident(GX *g, GXSurface *s, u32 *a, u32 *ag, u32 *sid, u32 *sgen)
{
    if (!sgen) return OS32_ERR_INVAL;
    *a = 1;
    *ag = 2;
    *sid = 3;
    *sgen = 4;
    return 0;
}

static int session(u32 a, GFX2_SessionInfo *si)
{
    *si = rgb565 ? (GFX2_SessionInfo){.display_fmt = GFX2_FMT_RGB565, .transfer_fmt = GFX2_FMT_RGB565} :
          (GFX2_SessionInfo){.colors = 256, .transfer_fmt = GFX2_FMT_INDEX8};
    return 0;
}

int gfx2_draw_palette(GX *g, u32 first, u32 n, const u32 *rgb)
{
    FAIL_IF(first != 16 || n != 216, "palette range");
    memcpy(palette + first, rgb, n * sizeof(*rgb));
    return 0;
}

int gfx2_draw_fill(GXSurface *s, GXRect r, GXColor c)
{
    FAIL_IF(r.w != 160 || r.h != 96 || c.value != (rgb565 ? 0xff000000 : 0), "black margins");
    return 0;
}

int gfx2_draw_present(GX *g, const GXRect *r)
{
    if (r) {
        if (mode == FILM32)
            FAIL_IF(r->x || r->y != 3 || r->w != 160 || r->h != 90, "wide area");
        else FAIL_IF(r->x != 16 || r->y || r->w != 128 || r->h != 96, "present area");
        presented++;
    }
    return 0;
}

static int submit(u32 a, const GFX2_Op *op, u32 n, u32 gen, u32 *done, u32 *fence)
{
    int wide = mode == FILM32;
    int w = wide ? 160 : 128, h = wide ? 90 : 96;
    if (op->rop) return OS32_ERR_INVAL;
    FAIL_IF(a != 1 || gen != 2 || n != 1 || op->op != GFX2_OP_HOSTDATA || op->dst != 3 ||
            op->dx != (wide ? 0 : 16) || op->dy != (wide ? 3 : 0) ||
            op->dw != w || op->dh != h || op->pitch != (rgb565 ? 256 : w) ||
            (mode < PS_SEEK && images >= (mode == JOIN ? 60 : 30)) || presented != images, "HOSTDATA");
    const u8 *p = (const u8 *)op->data;
    if (mode >= PAIR) {
        images++;
        *done = *fence = 1;
        return 0;
    }
    if (mode == GRAY1) {
        images++;
        *done = *fence = 1;
        return 0;
    }
    if (rgb565) {
        static const u8 stripe[3][2] = {{0,248},{224,7},{31,0}};
        for (int i = 0; i < 3; i++)
            FAIL_IF(memcmp(p + 20*256 + 2*(20 + 42*i), stripe[i], 2), "RGB565 stripe");
        images++;
        *done = *fence = 1;
        return 0;
    }
    for (int i = 0; i < 3; i++) {
        int x = 10 + 21*i;
        if (mode == ILACE) x = (x + 1 + 4*images) % 64;
        u32 rgb = palette[p[20*w + (x*w+63)/64]];
        u32 mask = 255u << (16 - 8*i);
        FAIL_IF((rgb & mask) != mask || (rgb & ~mask), "stripe");
    }
    int sum = 0;
    int band = w*h/3;
    for (int i = 2*band; i < 3*band; i += 4) {
        uint32_t indices;
        __builtin_memcpy(&indices, p+i, 4);
        sum += (palette[indices & 255] & 255) + (palette[(indices >> 8) & 255] & 255)
             + (palette[(indices >> 16) & 255] & 255) + (palette[indices >> 24] & 255);
    }
    /* Undo limited-range Y expansion. */
    level[images] = 16 + (sum * 64 + band*37) / (band*74);
    stamp[images++] = clock_us;
    *done = *fence = 1;
    return 0;
}

static int reject_picture(void *d, const MUnit *u)
{
    FAIL_IF(!u, "first video unit");
    return OS32_ERR_NOSYS;
}

static void check_pause(Media *m, int count)
{
    s64 stopped = m->now;
    u32 before = images;
    for (int i = 0; i < count; i++) {
        clock_us += 1000;
        unsigned long wait = 0;
        int rc = media_step(m, &wait);
        FAIL_IF((rc && (rc != 2 || wait != 10)) || images != before || m->now != stopped, "paused");
    }
}

/* MEDIA_STAGE5_DESIGN §8-3, scenes 5-7. */
static int ps_test(int scene)
{
    Media *m;
    MediaInfo info = {.size = sizeof(info)};
    int ts = scene >= 130;
    if (ts) mode = scene == 135 ? PS_SEEK : 5;
    int flags = scene == 8 || scene == 10 ? MEDIA_NOAUDIO : scene == 9 ? MEDIA_NOVIDEO : 0;
    ps_scene = scene;
    expected_rate = scene == AV2 ? 48000 : 44100;
    if (!(flags & MEDIA_NOAUDIO)) out_start = expected_rate;
    int open_rc = media_open("movie.mpg", flags, &m);
    if (scene == 134 || scene == 135) {
        FAIL_IF(open_rc || media_info(m, &info) || m->ai >= 0 ||
                (scene == 134 ? info.a_codec != MC_OTHER || info.a_why != MW_UNKNOWN :
                                info.a_codec || *info.a_name), "TS audio selection");
        FAIL_IF(media_video(m, &gx) || media_play(m), "TS video only");
        for (int i = 0; i < 8000; i++) {
            int rc = media_step(m, NULL);
            FAIL_IF(rc < 0, "TS video step");
            if (rc == 1) break;
            clock_us += 1000;
        }
        FAIL_IF(images != (scene == 134 ? 30 : 180) || channels, "TS video frames");
        return media_close(m);
    }
    if (scene == 132) {
        FAIL_IF(open_rc != OS32_ERR_NOSYS || media_info(m, &info) ||
                strcmp(info.v_name, "MPEG-TS") || info.v_codec != MC_OTHER ||
                info.a_codec != MC_OTHER, "TS scrambled");
        return media_close(m);
    }
    FAIL_IF(open_rc || media_info(m, &info) ||
            strcmp(info.container, ts ? "MPEG-TS" : "MPEG-PS") || strcmp(info.a_name, "MP2") ||
            (scene == 11 && !info.dur_ms) ||
            (scene == 5 && (info.dur_ms < 700 || info.dur_ms > 1100)), "PS info");
    if (!(flags & MEDIA_NOVIDEO)) FAIL_IF(media_video(m, &gx), "PS video");
    MDecoder decoder;
    if (refuse_video) {
        decoder = *m->vdec;
        decoder.put = reject_picture;
        m->vdec = &decoder;
    }
    FAIL_IF(media_play(m), "PS play");
    int rc = 0, stopped = 0;
    for (int i = 0; i < 4000; i++) {
        u32 before = images;
        int holding = m->vi >= 0 && m->v_end != 2 && m->vo.n < 18 && images <= 1;
        rc = media_step(m, NULL);
        FAIL_IF(holding && (running || !m->ao.hold), "early audio");
        FAIL_IF(rc < 0, "PS step");
        if (rc == 1) break;
        if (scene == PAUSE_AV && images == 3 && !stopped) {
            frame += expected_rate / 25;  /* The next picture is already due. */
            FAIL_IF(media_pause(m, 1), "PS pause");
            check_pause(m, 100);
            FAIL_IF(m->vo.n != 18, "paused queue");
            FAIL_IF(media_pause(m, 0), "PS resume");
            stopped = 1;
        }
        if (images > before && (scene == 5 || scene == AV2 || scene == JOIN || scene == 130)) {
            int us = (played_frames + frame) * 1000000ULL / expected_rate;
            int late = us - ((scene == AV2 ? 10022 : 10900) + 33333 * before);
            /* The first picture is up before the sound runs. */
            FAIL_IF(before ? late < 0 || late > 40000 : us, "PS sync");
        }
        if (scene == 10 && images == 3 && before == 2) clock_us += 1500000;  /* Only I24 is within one second. */
        clock_us += 1000;
    }
    FAIL_IF(rc != 1 || media_info(m, &info) || images != info.shown, "PS end");
    if (refuse_video) {
        FAIL_IF(images || m->vi >= 0 || m->pending || played_frames != 44928, "video refusal");
        return media_close(m);
    }
    if (scene == 11 || scene == 133) return media_close(m);
    FAIL_IF(scene == 131 && (images != 30 || played_frames != 44928), "TS resync");
    if (scene == PAUSE_AV) FAIL_IF(!stopped, "PS pause missed");
    if (scene == JOIN) {
        FAIL_IF(played_frames != 2 * 44928 || images != 60 || info.dropped, "PS join");
        for (int i = 0; i < 30; i++)
            FAIL_IF(abs(level[i+30] - 40 - 6*i) > 4, "PS join order");
        return media_close(m);
    }
    FAIL_IF((flags & MEDIA_NOAUDIO) ? channels != 0 :
            (channels != 1 || played_frames != (scene == AV2 ? 48384 : scene == 6 ? 23040 : 44928)), "PS sound");
    if (scene == 6)
        FAIL_IF(stamp[29] < 970000 || stamp[29] > 1050000, "PS clock handoff");
    if (scene == 10) {
        int key = 0;
        for (u32 i = 19; i < images; i++)
            if (abs(level[i] - 184) <= 4) key = 1;
        FAIL_IF(!key || !info.dropped || images + info.dropped != 30, "PS key");
    } else {
        FAIL_IF(images != (scene == 9 ? 0 : scene == 7 ? 15 : 30), "PS frames");
        for (u32 i = 0; i < images; i++)
            FAIL_IF(abs(level[i] - 40 - 6*(int)i) > 4, "PS order");
    }
    return media_close(m);
}

/* MEDIA_STAGE8_DESIGN §8, scenes 5–7. */
static int vob_test(int scene)
{
    Media *m;
    MediaInfo info = {.size = sizeof(info)};
    ps_scene = scene;
    out_start = expected_rate;
    int rc = media_open("movie.vob", 0, &m);
    FAIL_IF(media_info(m, &info), "VOB info");
    if (scene == LOCKED) {
        FAIL_IF(rc != OS32_ERR_NOSYS || strcmp(info.v_name, "MPEG-PS") ||
                info.v_codec != MC_OTHER || info.a_codec != MC_OTHER, "VOB scrambled open");
        return media_close(m);
    }
    FAIL_IF(rc || info.v_codec != MC_MPEG2, "VOB open");
    if (scene == SIX) FAIL_IF(info.a_codec || channels, "VOB six channels");
    else FAIL_IF(strcmp(info.a_name, scene == LPCM ? "LPCM" : "AC-3"), "VOB audio");
    FAIL_IF(media_video(m, &gx) || media_play(m), "VOB play");
    for (int i = 0; i < 2000; i++) {
        u32 before = images;
        rc = media_step(m, NULL);
        if (rc == 1 || rc < 0) break;
        FAIL_IF(scene == ONE && m->v_end != 2 && running, "short video cue");
        if (scene == VOB && images > before) {
            int us = (played_frames + frame) * 1000000ULL / expected_rate;
            FAIL_IF(abs(us - 33333*(int)before) > 40000, "VOB sync");
        }
        clock_us += 1000;
    }
    if (scene == LATE_LOCK) FAIL_IF(rc != OS32_ERR_NOSYS, "VOB scrambled step");
    else FAIL_IF(rc != 1 || images != (scene == ONE ? 1 : 12), "VOB end");
    if (scene == ONE) FAIL_IF(played_frames != 2*1536, "VOB one picture");
    return media_close(m);
}

/* MEDIA_STAGE10_DESIGN §5. Advance the simulated clock until time,
   the next display, or EOF (when neither condition is set). */
static int advance(Media *m, s64 until, int one)
{
    u32 before = images;
    for (int i = 0; i < 90000; i++) {
        int rc = media_step(m, NULL);
        FAIL_IF(rc < 0, "seek step");
        clock_us += 1000;
        if (rc == 1) return 1;
        if ((one && images != before) || (until && m->now >= until)) return 0;
    }
    FAIL("seek timeout");
}

static s64 first_sound(Media *m)
{
    for (int i = 0; i < 1000 && m->ao.r == m->ao.w; i++)
        FAIL_IF(media_step(m, NULL) != 0, "seek sheet");
    MSheet *s = &m->ao.sh[m->ao.r];
    FAIL_IF(m->ao.r == m->ao.w || s->id != played + 1, "seek sheet");
    return s->pts;
}

static int video_seek(int scene)
{
    Media *m;
    unsigned long got, back;
    ps_scene = scene;
    out_start = expected_rate;
    int raw = scene == RAW_SEEK || scene == PEAK_SEEK || scene == NO_RATE;
    FAIL_IF(media_open(raw ? "a.m2v" : "a.vob", 0, &m) ||
            media_video(m, &gx) || media_play(m), "seek open");
    if (scene == NO_RATE) {
        FAIL_IF(m->info.dur_ms || media_seek(m, 2000, NULL) != OS32_ERR_NOSYS, "raw estimate");
    } else if (scene == RESET_SEEK) {
        FAIL_IF(advance(m, 15000000, 0), "reset lead");
        unsigned long now = m->now / 1000;
        FAIL_IF(media_seek(m, now - 10000, &got) || got < now - 13000 || got > now - 5000 ||
                !advance(m, 0, 0), "reset back");
        /* Eleven 60-picture cells. Every picture shown twice measures the rewind. */
        int rewound = (int)images - 660;
        FAIL_IF(rewound < 150 || rewound > 390, "reset distance");

        /* At 8.5 s the PTS is near zero. Ten seconds ahead it is near 60 s. */
        FAIL_IF(media_seek(m, 0, NULL) || advance(m, 8500000, 0), "jump forward lead");
        now = m->now / 1000;
        FAIL_IF(media_seek(m, now + 10000, &got) || got < now + 9000 || got > now + 11000,
                "jump forward time");
        /* Each two-second cell occupies 1/11 of the file. */
        s64 pos = m->st[m->vi].pos;
        FAIL_IF(pos < size * 17 / 22 || pos > size * 20 / 22 || advance(m, 0, 1),
                "jump forward distance");
    } else if (scene == PEAK_SEEK) {
        FAIL_IF(m->info.dur_ms < 27000 || m->info.dur_ms > 33000 ||
                m->info.frames < 810 || m->info.frames > 990, "raw length");
        FAIL_IF(advance(m, 10000000, 0), "peak lead");
        FAIL_IF(media_seek(m, 20000, NULL) || !advance(m, 0, 0), "peak forward");
        /* got uses the same rate as the seek. Measure the actual skip from the tail. */
        int skipped = 900 - (int)images;
        FAIL_IF(skipped < 210 || skipped > 390, "peak distance");
    } else if (scene == RAW_SEEK) {
        FAIL_IF(advance(m, 1000000, 0), "raw estimate");
        u32 start = images;
        FAIL_IF(media_seek(m, 3000, NULL) || media_seek(m, 2000, &got) ||
                !advance(m, 0, 0), "raw forward");
        u32 left = images - start;
        FAIL_IF(!left || left >= 1200 - start, "raw remaining");
        start = images;
        FAIL_IF(media_seek(m, 1000, NULL) || !advance(m, 0, 0) || images - start <= left,
                "raw back");
        start = images;
        FAIL_IF(media_seek(m, 0, NULL) || !advance(m, 0, 0) || images - start != 1200,
                "raw restart");
    } else if (scene == JOIN_SEEK) {
        FAIL_IF(advance(m, 10000000, 0) || m->info.dur_ms >= 8000 ||
                media_seek(m, 8000, &got) || got < 7300 || got > 8700 ||
                advance(m, 0, 1), "seek past length");
        u32 start = images;
        FAIL_IF(!advance(m, 0, 0) || images == start || images - start >= 180, "seek joined tail");
    } else if (scene == JUMP_SEEK) {
        unsigned long pos, before, previous = 0;
        FAIL_IF(advance(m, 10000000, 0) || media_pos(m, &before), "seek jump lead");
        for (int i = 0; i < 2; i++) {
            u32 sound = played_frames, start = images;
            FAIL_IF(media_seek(m, i ? 5000 : 4000, NULL) || media_pos(m, &pos) ||
                    !pos || pos >= before || pos <= previous, "seek jump position");
            FAIL_IF(advance(m, m->now + 500000, 0) || images <= start + 1 || played_frames == sound ||
                    media_pos(m, &pos) || pos >= before, "seek jump playback");
            previous = pos;
        }
    } else {
        FAIL_IF(advance(m, 1000000, 0), "seek lead");
        if (scene == PS_SEEK) {
            FAIL_IF(media_seek(m, 3000, &got) || got < 2300 || got > 3700, "seek target");
            s64 t = m->now;
            FAIL_IF(advance(m, 0, 1) || shown_pts != t, "seek picture");
            s64 sound = first_sound(m);
            FAIL_IF(sound < t || sound >= t + 32000, "seek sound");
            u32 before = played_frames;
            FAIL_IF(!advance(m, 0, 0) || played_frames - before != (188 - sound / 32000) * 1536,
                    "seek samples");
            FAIL_IF(media_seek(m, 4000, &back) || back >= 6000, "seek back");
        }
        FAIL_IF(media_pause(m, 1) || media_seek(m, 2000, &got), "seek pause");
        paused = 1;
        u32 before = images;
        FAIL_IF(advance(m, 0, 1), "seek peek");
        FAIL_IF(images != before + 1, "seek preview");
        check_pause(m, 100);
        paused = 0;
        before = played_frames;
        FAIL_IF(media_pause(m, 0) || advance(m, m->now + 500000, 0) || played_frames == before, "seek resume");
        FAIL_IF(media_seek(m, 3000, NULL) || media_seek(m, 0, NULL) ||
                advance(m, 0, 1) || first_sound(m), "seek head");
        FAIL_IF(media_seek(m, 20000, NULL) || media_step(m, NULL) != 1, "seek end");
    }
    FAIL_IF(m->dropped, "seek dropped");
    return media_close(m);
}

/* The sound ends at 2 s of 6. Stop, seek past it and resume 5 s later: no time may be lost. */
static int tail_test(void)
{
    Media *m;
    unsigned long got;
    ps_scene = TAIL;
    out_start = expected_rate;
    FAIL_IF(media_open("a.vob", 0, &m) || media_video(m, &gx) || media_play(m) ||
            advance(m, 1000000, 0) || media_pause(m, 1) || media_seek(m, 4000, &got) ||
            got < 3000, "tail seek");
    paused = 1;
    u32 before = images;
    FAIL_IF(advance(m, 0, 1), "tail peek");
    for (int i = 0; i < 20; i++) {
        clock_us += 250000;
        check_pause(m, 1);
    }
    paused = 0;
    FAIL_IF(media_pause(m, 0) || !advance(m, 0, 0) || m->dropped ||
            images < before + 30, "tail resume");
    return media_close(m);
}

/* MEDIA_STAGE11_DESIGN §6. Use the same display and audio clock as the PS scenes. */
static int mp4_test(int scene)
{
    Media *m;
    MediaInfo info = {.size = sizeof(info)};
    int flags = scene == 104 ? MEDIA_NOVIDEO : scene == 105 ? MEDIA_NOAUDIO : 0;
    if (scene == 116) flags = MEDIA_NOVIDEO;
    if (scene == 114) flags = MEDIA_NOAUDIO;
    mode = 5;
    ps_scene = scene >= 112 ? scene : 5;
    expected_rate = 44100;
    if (scene != 102) out_start = expected_rate;
    int rc = media_open("movie", flags, &m);
    if (scene == 109) {
        FAIL_IF(rc != OS32_ERR_IO, "MP4 table");
        return 0;
    }
    FAIL_IF(scene == 102 && rc, "MP4 video only");
    FAIL_IF(!m || media_info(m, &info) || strcmp(info.container, "MP4"), "MP4 info");
    if (scene >= 102 && scene <= 104)
        FAIL_IF(info.a_why != MW_NOTBUILT || strcmp(info.a_name, "AAC"), "MP4 AAC");
    if (scene == 103 || scene == 105 || scene == 110)
        FAIL_IF(info.v_why != MW_NOTBUILT || strcmp(info.v_name, "H.264"), "MP4 AVC");
    if (scene == 103) {
        FAIL_IF(m->nst != 2 || m->st[0].nal_len != 4 || m->st[0].extra_len != 7 ||
                m->st[1].extra_len != 2 || memcmp(m->st[1].extra, "\x12\x10", 2), "MP4 config");
    }
    if (scene == 106)
        FAIL_IF(!info.v_codec || !info.a_codec || strcmp(info.v_name, "fMP4"), "MP4 fragmented");
    if (scene >= 103 && scene <= 106) {
        FAIL_IF(rc != OS32_ERR_NOSYS || channels, "MP4 flags");
        return media_close(m);
    }
    FAIL_IF(rc || (m->vi >= 0 && media_video(m, &gx)) || media_play(m), "MP4 play");
    unsigned long got;
    if (scene == 112) {
        FAIL_IF(advance(m, 0, 1) || shown_pts != 10000, "MP4 video start");
        /* The two leading B pictures put display two periods after decode. */
        FAIL_IF(media_seek(m, 300, &got) || got != 343 || advance(m, 0, 1) ||
                shown_pts != 343333 + 2 * 33333, "MP4 seek forward");
        FAIL_IF(first_sound(m) != 14LL * 1152 * 1000000 / 44100, "MP4 seek sound");
        FAIL_IF(media_seek(m, 950, &got) || got != 743 || advance(m, 0, 1) ||
                shown_pts != 743333 + 2 * 33333, "MP4 last key");
        FAIL_IF(media_seek(m, 600, &got) || got != 343, "MP4 seek back");
        FAIL_IF(media_seek(m, 0, &got) || got || advance(m, 0, 1) || first_sound(m), "MP4 head");
        FAIL_IF(media_seek(m, 2000, &got) || got != 743 || media_seek(m, 2000, &got) ||
                got != 2000 || media_step(m, NULL) != 1, "MP4 past");
    } else if (scene == 119) {
        FAIL_IF(advance(m, 0, 1) || media_seek(m, 300, &got) || got != 333 ||
                advance(m, 0, 1) || shown_pts != 333333 + 2 * 33333, "MOV partial key");
        FAIL_IF(advance(m, 0, 1) || shown_pts <= 400000, "MOV partial playback");
    } else if (scene == 113) {
        FAIL_IF(advance(m, 0, 1) || first_sound(m) != 500000, "MP4 late audio");
        FAIL_IF(media_seek(m, 733, &got) || got != 733 || advance(m, 0, 1) ||
                first_sound(m) != 500000 + 9LL * 1152 * 1000000 / 44100, "MP4 late seek");
    } else if (scene == 114) {
        FAIL_IF(media_seek(m, 10000, &got) || got != 12010 ||
                media_seek(m, 22010, &got) || got != 26410 ||
                media_seek(m, 16410, &got) || got != 12010, "MP4 long keys");
    } else if (scene == 115) {
        FAIL_IF(media_seek(m, 333, &got) || got != 333 || !advance(m, 0, 0) ||
                !images || played_frames != 26 * 1152, "MP4 no stss");
    } else if (scene == 116) {
        FAIL_IF(media_seek(m, 500, &got) || got != 522 || !advance(m, 0, 0) ||
                images || played_frames != 19 * 1152, "MP4 audio seek");
    } else if (scene == 117) {
        FAIL_IF(media_seek(m, 500, &got) || got != 500 || !advance(m, 0, 0) ||
                played_frames != 22050, "MP4 PCM seek");
    } else if (scene == 118) {
        FAIL_IF(media_seek(m, 500, NULL) || media_step(m, NULL) != 1, "MP4 zero step");
    }
    if (scene >= 112) return media_close(m);
    u32 start = 0;
    for (int i = 0; i < 4000; i++) {
        rc = media_step(m, NULL);
        FAIL_IF(rc < 0, "MP4 step");
        if (!start && !m->ao.hold) start = clock_us;
        if (rc == 1) break;
        clock_us += 1000;
    }
    FAIL_IF(rc != 1, "MP4 end");
    FAIL_IF(scene == 100 && reads > 4, "MP4 reads");
    if (scene == 107) return media_close(m);
    FAIL_IF((scene == 102 || scene == 111) ? channels != 0 :
            channels != 1 || played_frames != (scene == 108 ? 44100 : 44928), "MP4 sound");
    FAIL_IF(images != (scene == 108 || scene == 110 ? 0 : 30), "MP4 frames");
    for (int i = 0; i < (int)images; i++) {
        FAIL_IF(abs(level[i] - 40 - 6*i) > 4, "MP4 order");
        /* Measure from release, excluding the initial fill. */
        FAIL_IF(i == 1 && stamp[1] - start > 2*33333, "MP4 cadence");
        FAIL_IF(i && abs((int)(stamp[i] - stamp[1]) - 33333*(i - 1)) > 5000, "MP4 cadence");
    }
    return media_close(m);
}

/* MEDIA_STAGE11_DESIGN §6. I pictures at 33, 433 and 833 ms, AC-3 every 32 ms. */
static int mkv_test(int scene)
{
    Media *m;
    MediaInfo info = {.size = sizeof(info)};
    unsigned long got;
    mode = 5;
    ps_scene = scene;
    out_start = expected_rate;
    if (scene == 127) size = sizeof(file); /* Zero-filled tail of a Void element. */
    int rc = media_open("movie", scene == 126 ? MEDIA_NOVIDEO : 0, &m);
    FAIL_IF(!m || media_info(m, &info) || strcmp(info.container, "MKV"), "MKV info");
    if (scene == 127) {
        FAIL_IF(rc || info.v_codec != MC_MPEG2 || info.a_codec != MC_OTHER ||
                reads > 514, "MKV scan limit");
        return media_close(m);
    }
    if (scene == 126 || scene == 128) {
        FAIL_IF(rc || m->vi >= 0 || info.a_codec != MC_AC3 || media_play(m), "MKV audio only");
        FAIL_IF(media_seek(m, 500, &got) || got != 512 || advance(m, 700000, 0),
                "MKV audio forward");
        FAIL_IF(media_seek(m, 600, &got) || got != 320 || !advance(m, 0, 0) || images,
                "MKV audio back");
        return media_close(m);
    }
    if (scene == 125) {
        FAIL_IF(rc != OS32_ERR_NOSYS || strcmp(info.v_name, "OTHER") ||
                strcmp(info.a_name, "DTS"), "MKV unknown");
        return media_close(m);
    }
    FAIL_IF(rc || info.v_codec != MC_MPEG2 || info.a_codec != MC_AC3 ||
            media_video(m, &gx) || media_play(m), "MKV open");
    if (scene == 122) {
        FAIL_IF(!info.dur_ms || info.bitrate != size * 8000 / info.dur_ms, "MKV bitrate");
        FAIL_IF(media_seek(m, 300, &got) || got != 433 || advance(m, 0, 1) ||
                shown_pts != 433000, "MKV seek");
        FAIL_IF(first_sound(m) != 448000, "MKV seek sound");
        FAIL_IF(!advance(m, 0, 0) || media_seek(m, 600, &got) || got != 433 ||
                advance(m, 0, 1) || shown_pts != 433000, "MKV back");
        FAIL_IF(media_seek(m, 0, &got) || got || advance(m, 0, 1) ||
                shown_pts != 33000 || first_sound(m), "MKV head");
        FAIL_IF(media_seek(m, 950, &got) || got != 833 || advance(m, 0, 1) ||
                shown_pts != 833000, "MKV last key");
        FAIL_IF(media_seek(m, 1100, &got) || got != 1100 || media_step(m, NULL) != 1,
                "MKV end");
        images = presented = 0;
        FAIL_IF(media_seek(m, 0, NULL) || !advance(m, 0, 0) || images != 30,
                "MKV rewind frames");
    } else if (scene == 124) {
        FAIL_IF(!advance(m, 0, 0) || !images, "MKV cut");
    } else {
        FAIL_IF(advance(m, 0, 1), "MKV first");
        FAIL_IF(first_sound(m) != (scene == 121 ? 500000 : 0), "MKV start");
        if (scene == 123)
            FAIL_IF(media_seek(m, 600, &got) != OS32_ERR_NOSYS, "MKV missing cues");
        FAIL_IF(!advance(m, 0, 0) || played_frames != 32 * 1536, "MKV sound");
        /* 121 starts the audio clock 500 ms ahead, so late pictures may be dropped. */
        if (scene != 121)
            FAIL_IF(images != 30 || shown_pts != 1000000, "MKV frames");
    }
    return media_close(m);
}

static int avi_test(int scene)
{
    Media *m;
    MediaInfo info = {.size = sizeof(info)};
    unsigned long got;
    mode = 5;
    ps_scene = scene;
    out_start = expected_rate = 44100;
    int only = scene == 144 || scene == 145;
    FAIL_IF(media_open("movie", only ? MEDIA_NOVIDEO : 0, &m) ||
            media_info(m, &info) || strcmp(info.container, "AVI") ||
            info.dur_ms != 1000 || (!only && media_video(m, &gx)) || media_play(m), "AVI open");
    if (scene == 145) {
        FAIL_IF(media_seek(m, 500, &got) || got != 1013 || advance(m, 1100000, 0) ||
                media_seek(m, 1500, &got) || got != 2026 || advance(m, 2030000, 0) ||
                media_seek(m, 1700, &got) || got != 1013 || images, "AVI audio seek");
        FAIL_IF(media_seek(m, 2500, &got) || got != 2026 ||
                media_seek(m, 2500, &got) || got != 2500 || media_step(m, NULL) != 1,
                "AVI audio end");
    } else if (only) {
        FAIL_IF(advance(m, 700000, 0) || media_seek(m, 300, &got) || got || images,
                "AVI short back");
        FAIL_IF(media_seek(m, 500, &got) || got != 500 || media_step(m, NULL) != 1,
                "AVI short end");
    } else if (scene == 146) {
        FAIL_IF(advance(m, 0, 1) || media_seek(m, 0, &got) || got ||
                advance(m, 0, 1) || shown_pts || first_sound(m), "AVI rewind");
    } else if (scene == 141) {
        FAIL_IF(media_seek(m, 300, &got) || got != 333 || advance(m, 0, 1), "AVI seek");
        /* The open GOP starts with two B pictures before the I picture. */
        FAIL_IF(shown_pts != 399999 || first_sound(m) != 339591, "AVI sync");
        FAIL_IF(media_seek(m, 1200, &got) || got != 733 ||
                media_seek(m, 600, &got) || got != 333 || media_seek(m, 0, &got) || got ||
                media_seek(m, 1200, &got) || got != 733 ||
                media_seek(m, 1200, &got) || got != 1200 || media_step(m, NULL) != 1, "AVI keys");
    } else {
        if (scene != 140)
            FAIL_IF(media_seek(m, 500, NULL) != OS32_ERR_NOSYS, "AVI no index");
        FAIL_IF(!advance(m, 0, 0) || (scene == 143 ? !images || images >= 30 :
                images != 30 || played_frames != 44928), "AVI frames");
    }
    return media_close(m);
}

static int video_test(int scene)
{
    Media *m;
    MediaInfo info = {.size = sizeof(info)};
    size = fread(file, 1, sizeof(file), stdin);
    api.sys_time_now = time_now;
    api.gfx2_session_info = session;
    api.gfx2_submit = submit;
    api.gfx2_lock = lock_plane;
    api.gfx2_unlock = unlock_plane;
    api.gfx2_surface_desc = surface_desc;
    api.gfx2_adapter_gen = adapter_gen;
    mode = scene;
    api.gfx2_ext_caps = ext_caps;
    api.gfx2_extended = video_decode;
    api.gfx2_surface_create_ex = create_packet;
    api.gfx2_surface_free_ref = free_packet;
    static KernelAPI device_api;
    device_api = api;
    device = gx;
    device.api = &device_api;
    api.gfx2_lock = player_lock;
    if (scene >= 150) {
        int flags = scene == 154 ? MEDIA_NOVIDEO : 0;
        if (scene == 153 || (scene >= AVC_SEEK && scene <= AVC_MKV)) flags = MEDIA_NOAUDIO;
        ps_scene = scene;
        mode = 5;
        expected_rate = 44100;
        if (!(flags & MEDIA_NOAUDIO)) out_start = expected_rate;
        if (scene >= AVC_HIGH) {
            Source source;
            notice = scene == AVC_HIGH ? "H.264: only the Baseline profile can be played\n" :
                                    "H.264: only pictures up to 720x576 can be played\n";
            FAIL_IF(src_media_open("movie", 0, &source) || notice, "H264 refusal");
            int rc;
            do {
                clock_us += 1000;
                rc = source.step(NULL);
            } while (rc >= 0 && rc != 1);
            source.close();
            FAIL_IF(rc != 1 || images, "H264 audio only");
            return 0;
        }
        FAIL_IF(media_open("movie", flags, &m) || media_info(m, &info), "H264 open");
        if (scene != 154) {
            FAIL_IF(info.v_codec != MC_H264 || info.v_why ||
                    info.v_w != (scene == 151 ? 50 : 64) || info.v_h != (scene == 151 ? 38 : 48) ||
                    info.v_fps1000 != (scene == AVC_MKV ? 25000 : 30000) || media_video(m, &gx), "H264 info");
        }
        FAIL_IF(media_play(m), "H264 play");
        if (scene == AVC_SEEK || scene == AVC_LATE || scene == AVC_MKV) {
            unsigned long got;
            if (scene == AVC_LATE) {
                /* Drain through picture 18. At 1.62 s, only IDR 20 can recover. */
                FAIL_IF(advance(m, 0, 1) || advance(m, 0, 1), "H264 lead");
                clock_us = m->base_time + 1620000;
                for (int i = 2; i < 19; i++)
                    FAIL_IF(media_step(m, NULL) || images != i + 1, "H264 queue");
                avc_decoded = avc_index = 20;
            } else {
                FAIL_IF(advance(m, 100000, 0) || advance(m, 0, 1), "H264 lead");
                FAIL_IF(media_seek(m, 220, &got) || got != (scene == AVC_MKV ? 400 : 300), "H264 seek");
                avc_decoded = avc_index = 10;
            }
            FAIL_IF(!advance(m, 0, 0) || avc_index != 30, "H264 seek");
            if (scene == AVC_LATE) {
                /* At 1.65 s IDR 20 is too late as well. Pictures 21 to 29 are not keys. */
                avc_decoded = avc_index = 0;
                FAIL_IF(media_seek(m, 0, &got) || got || advance(m, 0, 1) || advance(m, 0, 1), "H264 lead");
                clock_us = m->base_time + 1650000;
                FAIL_IF(!advance(m, 0, 0) || avc_index != 19, "H264 seek");
            }
            if (scene == AVC_SEEK) {
                /* IDRs 0 and 20 share idr_pic_id, frame_num and POC. */
                avc_decoded = avc_index = 0;
                FAIL_IF(media_seek(m, 0, &got) || got || advance(m, 0, 1) ||
                        avc_index != 1, "H264 lead");
                FAIL_IF(media_seek(m, 500, &got) || got != 633, "H264 seek");
                avc_decoded = avc_index = 20;
                FAIL_IF(!advance(m, 0, 0) || avc_index != 30, "H264 seek");
            }
            return media_close(m);
        }
        FAIL_IF(!advance(m, 0, 0), "H264 play");
        if (scene == AVC_ZEROS) FAIL_IF(images != 30, "H264 zeros");
        if (scene == AVC_DAMAGE || scene == AVC_CUT) {
            FAIL_IF(scene == AVC_CUT ? images != 29 : (images < 14 || images > 30), "H264 damage");
            return media_close(m);
        }
        if (scene == 152) FAIL_IF(images != 30, "MKV H264 frames");
        FAIL_IF(images != (scene == 154 ? 0 : 30), "H264 frames");
        return media_close(m);
    }
    if (scene >= 140) return avi_test(scene);
    if (scene >= 130) return ps_test(scene);
    if (scene >= 120) return mkv_test(scene);
    if (scene >= 100) return mp4_test(scene);
    if (scene == ONE) return vob_test(scene);
    if (scene == TAIL) return tail_test();
    if (scene >= PS_SEEK) return video_seek(scene);
    if (scene >= VOB) return vob_test(scene);
    if ((scene >= 5 && scene <= AV2) || scene == JOIN || scene == PAUSE_AV) return ps_test(scene);
    if (scene == CHROMA) {
        FAIL_IF(media_open("bars", 0, &m) != OS32_ERR_NOSYS || media_info(m, &info) ||
                info.v_why != MW_UNKNOWN || info.v_codec != MC_MPEG2, "chroma");
        return media_close(m);
    }
    int mpeg2 = !scene || (scene >= BLIT && scene <= SLOW2) || scene >= ILACE;
    rgb565 = scene == 4;
    if (rgb565 && !hardware) test_yuy2();
    if (rgb565) {
        FAIL_IF(media_open("bars", MEDIA_NOVIDEO, &m) != OS32_ERR_NOSYS, "no audio");
        media_close(m);
    }
    FAIL_IF(media_open("bars", 0, &m) || media_info(m, &info) ||
            strcmp(info.v_name, mpeg2 ? "MPEG-2" : "MPEG-1") || info.v_w != 64 || info.v_h != 48 ||
            info.v_fps1000 != 30000 || !info.dur_ms, "video info");
    /* 15 three-field pictures and 15 two-field pictures at 60 fields/s. */
    if (scene == FILM32) FAIL_IF(abs((int)info.dur_ms - 1250) > 1, "3:2 length");
    if (short_pool) {
        FAIL_IF(media_video(m, &gx) != OS32_ERR_NOSPC || created != 19 || released != 19, "short pool");
        return media_close(m);
    }
    FAIL_IF(media_video(m, &gx) || media_play(m), "video open");
    if (whole_seek) {
        unsigned long got;
        FAIL_IF(media_seek(m, 200, &got) || !got || !advance(m, 0, 0) ||
                !images || images >= 30 || m->pending, "seek before first input");
    }
    int stopped = 0, full = 0;
    for (int i = 0; i < 3000; i++) {
        u32 before = images;
        int rc = media_step(m, NULL);
        if (m->vo.n == 18) full = 1;
        if (scene == FIELD && rc == OS32_ERR_NOSYS) return media_close(m);
        FAIL_IF(rc < 0 || (scene == FIELD && rc == 1), "video step");
        if (rc == 1) break;
        if (scene == 3 && images == 5 && !stopped) {
            FAIL_IF(media_pause(m, 1), "video pause");
            clock_us += 500000;
            check_pause(m, 20);
            FAIL_IF(media_pause(m, 0), "video resume");
            stopped = 1;
        }
        if (images > before) {
            if (scene == SLOW2 && images == 2) clock_us += 2000000;
            if (scene == 2) clock_us += 50000;
            if (scene == FILM_LATE) clock_us += 100000;
            if (whole_late && images == 3) clock_us += 1700000;
        }
        if (rc == 2) clock_us += 1000;
    }
    FAIL_IF(media_step(m, NULL) != 1 || media_info(m, &info) ||
            info.how != (hardware || blit() ? GFX2_HOW_HW : GFX2_HOW_SW) ||
            images != info.shown || presented != (hardware ? 0 : images) || attempts || channels, "video end");
    FAIL_IF(scene == 0 && !full, "full picture queue");
    if (whole_late) {
        FAIL_IF(images <= 3 || !info.dropped || images + info.dropped != 30 ||
                m->pending, "whole late recovery");
    } else if (!whole_seek && scene >= PAIR) {
        stamp[0] = m->base_time;  /* The preview precedes the start of the clock. */
        u32 expected = scene == PRIME ? 4 : scene == MISSING ? 7 : 12;
        FAIL_IF(images != expected || pictures != (scene == PRIME ? 1 : 2)*images ||
                info.dropped, "field frames");
        for (u32 i = 1; i < images; i++)
            if (scene != MISSING || i > 1)
                FAIL_IF(abs((int)(stamp[i] - stamp[i-1]) - 33333) > 1000, "field cadence");
    } else if (scene == GRAY1) {
        FAIL_IF(images != 1 || info.dropped, "MPEG-1 gray frame");
    } else if (scene == SLOW2) {
        /* I24 is over a second late after the queued pictures drain. */
        FAIL_IF(images < 19 || images + info.dropped != 30, "slow duration");
        for (u32 i = 1; i < images; i++) {
            FAIL_IF(level[i] <= level[i-1], "slow order");
            FAIL_IF(abs(level[i] - 184) <= 4, "slow key");
        }
    } else if (scene == 2 || scene == FILM_LATE) {
        FAIL_IF(!info.dropped || images + info.dropped != 30, "late drop");
        int ref = 0;
        for (u32 i = 0; i < images; i++) {
            int k = (level[i] - 40 + 3) / 6;
            FAIL_IF(i && level[i] <= level[i-1], "late order");
            if (k == ref) ref = ref == 27 ? 29 : ref + 3;
        }
        FAIL_IF(ref != 32, "late reference");
    } else if (!whole_seek) {
        if (mpeg2) FAIL_IF(images != 30 || info.dropped, "MPEG-2 frames");
        else FAIL_IF(images != 30 || info.dropped, "MPEG-1 frames");
        for (int i = 0; i < 30 && (!rgb565 || hardware); i++) {
            FAIL_IF(!whole && abs(level[i] - 40 - 6*i) > 4, "gray band");
            if (scene == FILM32)
                FAIL_IF(abs((int)(stamp[i] - stamp[0]) - ((5*i+1)/2)*1000000/60) > 1000, "field time");
            if (scene == FILM)
                FAIL_IF(abs((int)(stamp[i] - stamp[0]) - (3*i+1)/2 * 33333) > 1000, "film time");
            if (scene <= 1 && i)
                FAIL_IF(abs((int)(stamp[i] - stamp[i-1]) - 33333) > 1000, "video cadence");
        }
        if (scene == 3 || scene == FILM) {
            images = presented = 0;
            FAIL_IF((scene == 3 && !stopped) || media_seek(m, 0, NULL), "video rewind");
            for (int i = 0; i < 20 && !images; i++)
                FAIL_IF(media_step(m, NULL), "video restart");
            FAIL_IF(!images || abs(level[0] - 40) > 4, "first image");
        }
    }
    if (scene == BLIT && !whole_late && !whole_seek) {
        images = presented = 0;
        FAIL_IF(m->pending || media_seek(m, 0, NULL) || !advance(m, 0, 0) ||
                images != 30 || m->pending, "decode seek");
    }
    int rc = media_close(m);
    FAIL_IF(whole && (live || started || resets != 2 || !b_frames), "decode lifetime");
    FAIL_IF(nv12 || checks != (blit() || scene == FALLBACK), "blit lifetime");
    FAIL_IF(!blit() && (created != 20 || released != 20), "I420 lifetime");
    FAIL_IF(allocated || active, "overlay cleanup");
    return rc;
}

static int fit_test(void)
{
    static Media movie;
    movie.st[0] = (MStream){.w=720, .h=480, .par_n=1920, .par_d=2160};
    api.gfx2_caps = fit_caps;
    api.gfx2_head_info = fit_head;
    api.gfx2_ext_caps = fit_ext;
    api.gfx2_session_info = session;
    api.gfx2_mode_count = fit_count;
    api.gfx2_mode_get = fit_get;
    rgb565 = 1;
    fit_width = 640;
    fit_height = 480;
    FAIL_IF(!screen_open(&movie, 720) || switches, "fit software");
    fit_layer = 1;
    fit_max_w = 384;
    FAIL_IF(!screen_open(&movie, 720) || switches, "fit over layer width");
    fit_max_w = 720;
    FAIL_IF(!screen_open(&movie, 720) || switches != 1 || fit_width != 800 || fit_height != 600,
            "fit 4:3");
    movie.st[0].par_n = 7680;
    movie.st[0].par_d = 6480;
    fit_max_w = 0;
    FAIL_IF(!screen_open(&movie, 720) || switches != 2 || fit_width != 1024 || fit_height != 768,
            "fit 16:9");
    FAIL_IF(!screen_open(&movie, 720) || switches != 2, "fit unchanged");
    return 0;
}

static int tiny_pcm(void)
{
    MAout a = {0};
    MStream stream = {.hz = 48000, .ch = 1, .bits = 16};
    s16 samples[48] = {1};
    MPcmOut o;
    out_start = expected_rate;
    FAIL_IF(aout_open(&a, expected_rate, 1, 4096), "tiny open");
    for (int ms = 0; ms < 100; ms++) {
        FAIL_IF(!aout_room(&a, &o) ||
                md_pcm.audio(&stream, (const u8 *)samples, sizeof(samples), 0, &o) != sizeof(samples) ||
                aout_push(&a, &o, ms * 1000, 0) || running, "tiny fill");
    }
    FAIL_IF(!submitted, "tiny buffering");
    FAIL_IF(!aout_room(&a, &o) || aout_push(&a, &o, 100000, 1) || !running, "tiny start");
    for (int i = 0; i < 10; i++) sndl_pump();
    FAIL_IF(played_frames != 4800, "tiny playback");
    aout_close(&a);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "tiny")) return tiny_pcm();
    if (argc == 2 && !strcmp(argv[1], "fit")) return fit_test();
    if (argc == 2 && !strcmp(argv[1], "cue")) return cue_test();
    if (argc == 3 && !strcmp(argv[1], "video")) {
        hardware = !strcmp(argv[2], "4hw");
        whole_late = !strcmp(argv[2], "whole-late");
        whole_seek = !strcmp(argv[2], "whole-seek");
        whole = whole_late || whole_seek || !strcmp(argv[2], "whole");
        short_pool = !strcmp(argv[2], "short-pool");
        refuse_video = !strcmp(argv[2], "refuse");
        return video_test(whole ? BLIT : refuse_video ? 5 : atoi(argv[2]));
    }
    if (argc > 1 && argv[1][0] == '-') return mplay_main(argc, argv, &api);
    Media *m;
    MediaInfo info = {.size = sizeof(info)};
    FAIL_IF(out_open(48000) || out_open(48000) || attempts != 3 || drains, "48 kHz");
    FAIL_IF(out_open(44100) || attempts != 5 || drains != 1, "44.1 kHz");
    int seek = argc == 4;
    int adpcm = argc >= 3 && strstr(argv[1], "ADPCM");
    int flac = argc >= 2 && !strcmp(argv[1], "FLAC");
    int chain = argc >= 3 && !strcmp(argv[1], "chain");
    int vorbis = chain || (argc >= 3 && !strcmp(argv[1], "Vorbis"));
    if (vorbis || (flac && argc >= 3 && !strcmp(argv[2], "2"))) expected_rate = 44100;
    int ac3 = argc >= 3 && !strcmp(argv[1], "AC-3");
    if (ac3 && !strcmp(argv[2], "st44")) expected_rate = 44100;
    if (ac3 && !strcmp(argv[2], "mono")) expected_rate = 32000;
    int aac = argc >= 3 && !strcmp(argv[1], "AAC");
    int packed = aac && strstr(argv[2], "packed");
    int damaged = packed || (aac && (strstr(argv[2], "cut") || strstr(argv[2], "gap")));
    if (aac) expected_rate = strstr(argv[2], "tone") ? 44100 : 22050;
    int mp3 = !aac && !ac3 && argc >= 3 && !flac && !vorbis && !adpcm && strcmp(argv[1], "PCM");
    if (adpcm) expected_rate = 11025;
    if (mp3) expected_rate = !strcmp(argv[1], "plain") ? 22050 : 44100;
    size = fread(file, 1, sizeof(file), stdin);
    for (int i = 0; i < 2; i++) {
        caps = i ? OS32_CPU_MMX : OS32_CPU_FPU;
        FAIL_IF(media_open("tone", 0, &m) != OS32_ERR_NOSYS ||
                media_info(m, &info) || info.cpu_ok, "cpu");
        media_close(m);
    }
    caps = OS32_CPU_FPU | OS32_CPU_MMX;
    int rc = media_open(aac ? "tone.aac" : "tone", 0, &m);
    if (argc == 3 && !strcmp(argv[1], "reject")) {
        int absent = !strcmp(argv[2], "absent");
        FAIL_IF(rc != OS32_ERR_NOSYS || media_info(m, &info) ||
                info.a_why != (absent ? MW_NOTBUILT : MW_UNKNOWN) ||
                strcmp(info.a_name, absent ? "AAC" : argv[2]), "AAC reject");
        media_close(m);
        return 0;
    }
    if (argc == 2) {
        if (!strcmp(argv[1], "multi") || !strcmp(argv[1], "notbuilt")) {
            int multi = !strcmp(argv[1], "multi");
            FAIL_IF(rc != OS32_ERR_NOSYS || media_info(m, &info) ||
                    info.a_why != (multi ? MW_UNKNOWN : MW_NOTBUILT) ||
                    strcmp(info.a_name, multi ? "AAC 5.1ch" : "AAC") ||
                    (multi && info.a_ch != 6) || !info.dur_ms, "AAC unsupported");
            media_close(m);
            return 0;
        }
        if (!strcmp(argv[1], "prefix")) {
            FAIL_IF(rc != OS32_ERR_IO, "AC-3 prefix");
            media_close(m);
            return 0;
        }
        if (!strcmp(argv[1], "E-AC-3")) {
            FAIL_IF(rc != OS32_ERR_NOSYS || media_info(m, &info) || info.a_why != MW_UNKNOWN ||
                    strcmp(info.container, argv[1]) || strcmp(info.a_name, argv[1]) ||
                    info.a_hz != 48000 || info.a_ch != 2 || info.dur_ms || info.bitrate, "E-AC-3");
            media_close(m);
            return 0;
        }
        if (flac || !strcmp(argv[1], "Opus")) {
            FAIL_IF(rc != OS32_ERR_NOSYS || media_info(m, &info) || info.a_why != MW_UNKNOWN ||
                    strcmp(info.container, flac ? "FLAC" : "Ogg") || strcmp(info.a_name, argv[1]) ||
                    (flac && info.a_ch != 6), "unsupported pull");
            media_close(m);
            return 0;
        }
        int high = !strcmp(argv[1], "192001");
        FAIL_IF(rc != OS32_ERR_NOSYS || media_info(m, &info) || info.a_why != MW_UNKNOWN ||
                strcmp(info.container, "WAV") || strcmp(info.a_name, high ? "PCM" : argv[1]) ||
                info.a_ch != (high ? 1 : 3) || info.a_hz != (high ? 192001 : 48000), "unknown");
        media_close(m);
        return 0;
    }
    FAIL_IF(rc || media_info(m, &info) || media_play(m), "open");
    if (aac) {
        unsigned duration = expected_rate == 44100 ? 1044 : 1068;
        FAIL_IF((!packed && strcmp(info.container, "AAC")) ||
                strcmp(info.a_name, strstr(argv[2], "HE") ? "HE-AAC" : "AAC") ||
                (strstr(argv[2], "TS") && info.v_why != MW_UNKNOWN) ||
                info.a_codec != MC_AAC || info.a_hz != expected_rate ||
                info.a_ch != channels || channels != (expected_rate == 44100 ? 1 : 2) ||
                (!damaged && labs((long)info.dur_ms - duration) > duration / 20),
                "AAC format");
    }
    if (ac3) {
        unsigned input = !strcmp(argv[2], "s51") ? 6 : expected_rate == 32000 ? 1 : 2;
        unsigned duration = input == 6 ? 512 : input == 1 ? 1008 : expected_rate == 44100 ? 1010 :
                            !strcmp(argv[2], "cut") ? 320 : 1024;
        FAIL_IF(strcmp(info.container, "AC-3") || strcmp(info.a_name, "AC-3") ||
                info.a_codec != MC_AC3 || info.a_hz != expected_rate || info.a_ch != input ||
                channels != (input == 1 ? 1 : 2) || info.dur_ms != duration ||
                info.bitrate != (input == 6 ? 224000 : input == 1 ? 64000 : 96000), "AC-3 format");
    }
    if (flac || vorbis) {
        FAIL_IF(strcmp(info.container, flac ? "FLAC" : "Ogg") ||
                strcmp(info.a_name, flac ? "FLAC" : "Vorbis") ||
                info.a_codec != (flac ? MC_FLAC : MC_VORBIS) ||
                info.a_ch != channels || channels != (unsigned)(argv[2][0] - '0') ||
                info.a_hz != (channels == 1 ? 96000 : 44100) ||
                info.dur_ms != (chain ? 3000 : vorbis ? 2000 : channels == 1 ? 125 : 250),
                "pull format");
    }
    if (mp3) {
        FAIL_IF(strcmp(info.container, "MPEG") || strcmp(info.a_name, "MP3") ||
                info.a_codec != MC_MPA || info.a_hz != expected_rate ||
                info.a_ch != channels || channels != (unsigned)(argv[2][0] - '0'), "MP3 format");
        FAIL_IF(info.dur_ms != (expected_rate == 44100 ? 1044 : 1071), "MP3 duration");
    }
    if (adpcm) {
        FAIL_IF(info.a_codec != MC_ADPCM || strcmp(info.a_name, argv[1]) ||
                channels != argv[2][0] - '0' || info.dur_ms != (channels == 2 ? 1014 : 2031), "ADPCM format");
    }
    if (seek) {
        seek_test(m, &info, !strcmp(argv[3], "edges"));
        media_close(m);
        return 0;
    }
    paused = 1;
    FAIL_IF(media_pause(m, 1), "initial pause");
    unsigned long ms = 0;
    int resume = 12;
    for (int i = 0; i < 5000; i++) {
        if (i == resume) {
            paused = 0;
            FAIL_IF(media_pause(m, 0), "resume");
        }
        if (!paused && resume == 12 && !aac && submitted != played &&
            (aout_ahead(&m->ao) >= expected_rate * 751 / 1000 / 2 || m->ao.done)) {
            resume = i + 6;
            FAIL_IF(!running || media_pause(m, 1), "stop");
            paused = 1;
        }
        rc = media_step(m, 0);
        FAIL_IF(rc < 0, "step");
        unsigned long now;
        FAIL_IF(media_pos(m, &now) || now < ms || (paused && now != ms), "clock");
        ms = now;
        if (rc == 1) {
            FAIL_IF(ac3 && expected_rate == 44100 && played_frames != 44544, "AC-3 44 frames");
            FAIL_IF(packed && reads > 4, "AAC reads");
            FAIL_IF(chain && played_frames != 88200, "Vorbis chain frames");
            FAIL_IF(played != submitted ||
                    (!damaged && ms != (chain ? 2000 : info.dur_ms)), "end");
            media_close(m);
            return 0;
        }
    }
    FAIL("timeout");
}
