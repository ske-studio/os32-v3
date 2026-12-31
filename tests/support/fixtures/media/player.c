#include "sndl.h"
#include "os32_media.h"
#include "os32_cpu.h"
#include "../fail.h"
#include <stdio.h>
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
static u32 submitted, played, returned, channels, frame;
static int running, paused;
#define main mplay_main
#include "../../../../userland/cmds/mplay/mplay.c"
#undef main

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
int sndl_voice_reset(unsigned long voice) { running = 0; played = submitted; return 0; }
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
    FAIL_IF(paused && running, "pause");
    if (running && played < submitted) {
        u32 i = played % 3;
        frame += 512;
        if (frame * channels * 2 >= queue[i].bytes) {
            fwrite(queue[i].pcm, 1, queue[i].bytes, stdout);
            frame = 0;
            played++;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    Media *m;
    MediaInfo info = {.size = sizeof(info)};
    FAIL_IF(out_open(48000) || out_open(48000) || attempts != 3 || drains, "48 kHz");
    FAIL_IF(out_open(44100) || attempts != 5 || drains != 1, "44.1 kHz");
    int mp3 = argc == 3;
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
        int high = !strcmp(argv[1], "192001");
        FAIL_IF(rc != OS32_ERR_NOSYS || media_info(m, &info) || info.a_why != MW_UNKNOWN ||
                strcmp(info.container, "WAV") || strcmp(info.a_name, high ? "PCM" : argv[1]) ||
                info.a_ch != (high ? 1 : 3) || info.a_hz != (high ? 192001 : 48000), "unknown");
        media_close(m);
        return 0;
    }
    FAIL_IF(rc || media_info(m, &info) || media_play(m), "open");
    if (mp3) {
        FAIL_IF(strcmp(info.container, "MPEG") || strcmp(info.a_name, "MP3") ||
                info.a_codec != MC_MPA || info.a_hz != expected_rate ||
                info.a_ch != channels || channels != (unsigned)(argv[2][0] - '0'), "MP3 format");
        FAIL_IF(info.dur_ms != (expected_rate == 44100 ? 1044 : 1071), "MP3 duration");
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
            FAIL_IF(played != submitted || ms != info.dur_ms, "end");
            media_close(m);
            return 0;
        }
    }
    FAIL("timeout");
}
