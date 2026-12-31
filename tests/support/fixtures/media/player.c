#include "sndl.h"
#include "os32_media.h"
#include "os32_gfx2_video.h"
#include "os32_gfx2_ext2d.h"
#include "os32_cpu.h"
#include "../fail.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char file[3000000];
static u32 size, offset, caps = OS32_CPU_FPU | OS32_CPU_MMX;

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
    FAIL_IF(n > 32768 || offset + n > size, "read bounds");
    memcpy(dst, file + offset, n);
    offset += n;
    return n;
}

static KernelAPI api = {.sys_open = open_file, .sys_close = close_file, .sys_stat64 = stat_file,
                        .sys_lseek64 = seek_file, .sys_read = read_file};
KernelAPI *kapi = &api;

static struct { const void *pcm; u32 bytes; } queue[3];
static u32 played_frames;
static u32 submitted, played, returned, channels, frame;
static int running, paused;
#define main mplay_main
#include "../../../../userland/cmds/mplay/mplay.c"
#undef main

/* 引数の誤りは音の初期化より前に返る。 */
void os32_msg_bind(const char *scope, void *(*alloc)(unsigned long), unsigned long cap) {}
const char *os32_msg(unsigned long id, const char *en) { return en; }
void os32_out(const char *fmt, ...) {}
int sndl_init(KernelAPI *api) { FAIL("unexpected init"); }
void src_media_summary(void) {}
int src_media_info(const char *path) { FAIL("unexpected info"); }
int src_cd_info(const char *path) { FAIL("unexpected CD"); }
int src_media_open(const char *path, unsigned long flags, Source *s) { FAIL("unexpected open"); }
int src_cd_open(const char *path, unsigned first, unsigned last, int repeat, Source *s)
{
    FAIL("unexpected CD open");
}
utf8_decode_t utf8_decode(const u8 *src) { FAIL("unexpected title"); }
u8 unicode_to_ank(u32 codepoint) { FAIL("unexpected title"); }

static int ps_scene;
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
    FAIL_IF(!bytes || submitted - returned >= 3, "submit");
    FAIL_IF(bytes > 16384 * channels * 2, "sheet capacity");
    queue[submitted % 3].pcm = pcm;
    queue[submitted % 3].bytes = bytes;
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
        u32 i = played % 3;
        frame += ps_scene ? 44 : 512;
        if (frame * channels * 2 >= queue[i].bytes) {
            played_frames += queue[i].bytes / (2 * channels);
            fwrite(queue[i].pcm, 1, queue[i].bytes, stdout);
            frame = 0;
            played++;
        }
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
static u32 clock_us, palette[256], images, presented, stamp[30];
static int level[30];

static int rgb565, hardware, allocated, active;
static u8 planes[4][48][80];

int gfx2_video_create(u32 a, u32 ag, u32 fmt, u32 w, u32 h, u32 pool, GFX2_VideoAllocation *out)
{
    if (!rgb565) return OS32_ERR_NOSYS;
    FAIL_IF(w != 64 || h != 48 || pool != GFX2_POOL_VRAM || allocated >= 2, "video allocation");
    u32 sid = 4 + 2 * allocated++;
    out->frame = (GFX2_VideoFrame){fmt, w, h, {{sid,1},{sid+1,1}}};
    return 0;
}

int gfx2_video_free(u32 a, u32 ag, GFX2_VideoAllocation *inout)
{
    FAIL_IF(active || !allocated, "overlay release");
    allocated--;
    return 0;
}

static int lock_plane(u32 sid, u32 flags, void **va, u32 *pitch)
{
    FAIL_IF(sid < 4 || sid > 7 || (sid & ~1u) == active, "overlay lock");
    *pitch = sizeof(planes[0][0]);
    *va = planes[sid-4];
    return 0;
}

static int unlock_plane(u32 sid) { return 0; }

int gfx2_draw_extended(GX *g, GXSurface *dst, GXSurface *src, GXSurface *aux,
                       const GFX2_ExtHeader *cmd)
{
    if (cmd->code == GFX2_EXT_OVERLAY_OFF) {
        active = 0;
        return 0;
    }
    const GFX2_VideoOverlaySet *set = (const GFX2_VideoOverlaySet *)cmd;
    FAIL_IF(cmd->code != GFX2_EXT_OVERLAY_SET || allocated != 2 ||
            set->filter != GFX2_VIDEO_FILTER_BILINEAR || set->target.x != 16 ||
            set->target.w != 128 || set->target.h != 96 || set->key_mode, "overlay set");
    if (set->check)
        return hardware && set->f.fmt == GFX2_VIDEO_FMT_NV12 ? GFX2_HOW_HW : GFX2_HOW_SW;
    int sid = set->f.p[0].sid;
    FAIL_IF(!hardware || images >= 30 || (sid != 4 && sid != 6) || active == sid, "overlay flip");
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

int gfx2_draw_enter(u32 mode, GX **g) { FAIL("unexpected display"); }
int gfx2_draw_close(GX *g) { FAIL("unexpected close"); }
int gfx2_draw_screen(GX *g, GXSurface **s) { *s = (GXSurface *)g; return 0; }
int gfx2_draw_screen_info(GX *g, int *w, int *h, u32 *colors)
{
    if (!w || !h || !colors) return OS32_ERR_INVAL;
    *w = 160;
    *h = 96;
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
    *si = rgb565 ? (GFX2_SessionInfo){.transfer_fmt = GFX2_FMT_RGB565} :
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
        FAIL_IF(r->x != 16 || r->y || r->w != 128 || r->h != 96, "present area");
        presented++;
    }
    return 0;
}

static int submit(u32 a, const GFX2_Op *op, u32 n, u32 gen, u32 *done, u32 *fence)
{
    if (op->rop) return OS32_ERR_INVAL;
    FAIL_IF(a != 1 || gen != 2 || n != 1 || op->op != GFX2_OP_HOSTDATA || op->dst != 3 ||
            op->dx != 16 || op->dy || op->dw != 128 || op->dh != 96 || op->pitch != (rgb565 ? 256 : 128) ||
            images >= 30 || presented != images, "HOSTDATA");
    const u8 *p = (const u8 *)op->data;
    if (rgb565) {
        static const u8 stripe[3][2] = {{0,248},{224,7},{31,0}};
        for (int i = 0; i < 3; i++)
            FAIL_IF(memcmp(p + 20*256 + 2*(20 + 42*i), stripe[i], 2), "RGB565 stripe");
        images++;
        *done = *fence = 1;
        return 0;
    }
    for (int i = 0; i < 3; i++) {
        u32 rgb = palette[p[20*128 + 20 + 42*i]];
        u32 mask = 255u << (16 - 8*i);
        FAIL_IF((rgb & mask) != mask || (rgb & ~mask), "stripe");
    }
    int sum = 0;
    for (int i = 64*128; i < 96*128; i++) sum += palette[p[i]] & 255;
    /* Undo limited-range Y expansion. */
    level[images] = 16 + (sum * 64 + 2048*74) / (4096*74);
    stamp[images++] = clock_us;
    *done = *fence = 1;
    return 0;
}

/* MEDIA_STAGE5_DESIGN §8-3, scenes 5-7. */
static int ps_test(int scene)
{
    Media *m;
    MediaInfo info = {.size = sizeof(info)};
    int flags = scene == 8 || scene == 10 ? MEDIA_NOAUDIO : scene == 9 ? MEDIA_NOVIDEO : 0;
    ps_scene = scene;
    expected_rate = 44100;
    if (!(flags & MEDIA_NOAUDIO)) out_start = expected_rate;
    FAIL_IF(media_open("movie.mpg", flags, &m) || media_info(m, &info) ||
            strcmp(info.container, "MPEG-PS") || strcmp(info.a_name, "MP2") ||
            (scene == 11 && !info.dur_ms) ||
            (scene == 5 && (info.dur_ms < 700 || info.dur_ms > 1100)), "PS info");
    if (!(flags & MEDIA_NOVIDEO)) FAIL_IF(media_video(m, (GX *)&api), "PS video");
    FAIL_IF(media_play(m), "PS play");
    int rc = 0;
    for (int i = 0; i < 4000; i++) {
        u32 before = images;
        rc = media_step(m, NULL);
        FAIL_IF(rc < 0, "PS step");
        if (rc == 1) break;
        if (images > before && scene == 5) {
            int us = (played_frames + frame) * 1000000ULL / 44100;
            int late = us - (10900 + 33333 * before);
            FAIL_IF(late < 0 || late > 40000, "PS sync");
        }
        if (scene == 10 && images == 3 && before == 2) clock_us += 2000000;
        clock_us += 1000;
    }
    FAIL_IF(rc != 1 || media_info(m, &info) || images != info.shown, "PS end");
    if (scene == 11) return media_close(m);
    FAIL_IF((flags & MEDIA_NOAUDIO) ? channels != 0 :
            (channels != 1 || played_frames != (scene == 6 ? 23040 : 44928)), "PS sound");
    if (scene == 6)
        FAIL_IF(stamp[29] < 970000 || stamp[29] > 1050000, "PS clock handoff");
    if (scene == 10) {
        FAIL_IF(images < 4 || !info.dropped || images + info.dropped != 30 ||
                (abs(level[3] - 112) > 4 && abs(level[3] - 184) > 4), "PS key");
    } else {
        FAIL_IF(images != (scene == 9 ? 0 : scene == 7 ? 15 : 30), "PS frames");
        for (u32 i = 0; i < images; i++)
            FAIL_IF(abs(level[i] - 40 - 6*(int)i) > 4, "PS order");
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
    if (scene >= 5) return ps_test(scene);
    rgb565 = scene == 4;
    if (rgb565) {
        FAIL_IF(media_open("bars", MEDIA_NOVIDEO, &m) != OS32_ERR_NOSYS, "no audio");
        media_close(m);
    }
    FAIL_IF(media_open("bars", 0, &m) || media_info(m, &info) ||
            strcmp(info.v_name, "MPEG-1") || info.v_w != 64 || info.v_h != 48 ||
            info.v_fps1000 != 30000 || info.dur_ms, "MPEG-1 info");
    FAIL_IF(media_video(m, (GX *)&api) || media_play(m), "video open");
    int stopped = 0;
    for (int i = 0; i < 3000; i++) {
        u32 before = images;
        int rc = media_step(m, NULL);
        FAIL_IF(rc < 0, "video step");
        if (rc == 1) break;
        if (scene == 3 && images == 5 && !stopped) {
            FAIL_IF(media_pause(m, 1), "video pause");
            clock_us += 500000;
            for (int j = 0; j < 20; j++)
                FAIL_IF(media_step(m, NULL) != 2 || images != 5, "video stopped");
            FAIL_IF(media_pause(m, 0), "video resume");
            stopped = 1;
        }
        if (scene == 2 && images > before) clock_us += 50000;
        if (rc == 2) clock_us += 1000;
    }
    FAIL_IF(media_step(m, NULL) != 1 || media_info(m, &info) ||
            info.how != (hardware ? GFX2_HOW_HW : GFX2_HOW_SW) ||
            images != info.shown || presented != (hardware ? 0 : images) || attempts || channels, "video end");
    if (scene == 2) {
        FAIL_IF(!info.dropped || images + info.dropped != 30, "late drop");
        int ref = 0;
        for (u32 i = 0; i < images; i++) {
            int k = (level[i] - 40 + 3) / 6;
            FAIL_IF(i && level[i] <= level[i-1], "late order");
            if (k == ref) ref = ref == 27 ? 29 : ref + 3;
        }
        FAIL_IF(ref != 32, "late reference");
    } else {
        FAIL_IF(images != 30 || info.dropped, "MPEG-1 frames");
        for (int i = 0; i < 30 && (!rgb565 || hardware); i++) {
            FAIL_IF(abs(level[i] - 40 - 6*i) > 4, "gray band");
            if (scene == 1 && i)
                FAIL_IF(abs((int)(stamp[i] - stamp[i-1]) - 33333) > 1000, "video cadence");
        }
        if (scene == 3) {
            images = presented = 0;
            FAIL_IF(!stopped || media_seek(m, 0, NULL), "video rewind");
            for (int i = 0; i < 20 && !images; i++)
                FAIL_IF(media_step(m, NULL), "video restart");
            FAIL_IF(!images || abs(level[0] - 40) > 4, "first image");
        }
    }
    int rc = media_close(m);
    FAIL_IF(allocated || active, "overlay cleanup");
    return rc;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "video")) {
        hardware = !strcmp(argv[2], "4hw");
        return video_test(atoi(argv[2]));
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
    int mp3 = !ac3 && argc >= 3 && !flac && !vorbis && !adpcm && strcmp(argv[1], "PCM");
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
    int rc = media_open("tone", 0, &m);
    if (argc == 2) {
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
    for (int i = 0; i < 5000; i++) {
        if (i == 12 || i == 22) {
            paused = 0;
            FAIL_IF(media_pause(m, 0), "resume");
        }
        if (i == 16) {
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
            FAIL_IF(chain && played_frames != 88200, "Vorbis chain frames");
            FAIL_IF(played != submitted || ms != (chain ? 2000 : info.dur_ms), "end");
            media_close(m);
            return 0;
        }
    }
    FAIL("timeout");
}
