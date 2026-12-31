#include "mplay.h"
#include "os32_media.h"

static Media *media;
static MediaInfo info;
static unsigned shown, dropped;
static const char *watching;

void src_media_summary(void)
{
    if (dropped) os32_msg_printf(M_DROPPED, dropped, shown + dropped);
}

static int step(unsigned long *wait)
{
    return media_step(media, wait);
}

static int pause_media(int on)
{
    return media_pause(media, on);
}

static int skip(int dir)
{
    return 0;
}

static int seek_media(int relative, long ms)
{
    unsigned long pos = 0;
    if (relative && media_pos(media, &pos)) return OS32_ERR_IO;
    if (info.dur_ms && pos > info.dur_ms) pos = info.dur_ms;  /* 長さは見積もりの事がある */
    long long target = (long long)pos + ms;
    if (target < 0) target = 0;
    if (info.dur_ms && target >= info.dur_ms) return 0;
    int rc = media_seek(media, target, NULL);
    return !rc || rc == OS32_ERR_NOSYS ? 1 : rc;
}

static int volume_media(long cb)
{
    return info.a_codec ? media_volume(media, cb) : 0;
}

static void describe_audio(char *buf, unsigned cap)
{
    if (!info.dur_ms) {
        snprintf(buf, cap, "%s %lu.%lukHz %luch", info.a_name,
                 info.a_hz / 1000, info.a_hz / 100 % 10, info.a_ch);
        return;
    }
    snprintf(buf, cap, "%s %lu.%lukHz %luch %lukbps", info.a_name,
             info.a_hz / 1000, info.a_hz / 100 % 10, info.a_ch, (info.bitrate + 500) / 1000);
}

static int line(char *buf, unsigned cap)
{
    unsigned long ms;
    if (media_pos(media, &ms)) return OS32_ERR_IO;
    unsigned long t = ms / 1000, end = info.dur_ms / 1000;
    char detail[80];
    describe_audio(detail, sizeof(detail));
    if (!info.dur_ms) snprintf(buf, cap, "%02lu:%02lu / --:--  %s", t / 60, t % 60, detail);
    else snprintf(buf, cap, "%02lu:%02lu / %02lu:%02lu  %s", t / 60, t % 60, end / 60, end % 60, detail);
    return 0;
}

static void close_media(void)
{
    if (media && !media_info(media, &info)) {
        shown += info.shown;
        dropped += info.dropped;
        if (watching && info.v_why) unsupported(watching);
    }
    watching = 0;
    media_close(media);
    media = 0;
}

static int read_info(const char *path, unsigned long flags)
{
    int rc = media_open(path, flags, &media);
    info.size = sizeof(info);
    if (media) media_info(media, &info);
    if (!rc) return 0;
    if (rc == OS32_ERR_NOSYS) {
        if (!info.cpu_ok) os32_out("%s", os32_msg(M_CPU));
        else if ((flags & MEDIA_NOAUDIO) && !info.v_codec) os32_out(os32_msg(M_NO_VIDEO), path);
        else if ((flags & MEDIA_NOVIDEO) && !info.a_codec) os32_out(os32_msg(M_NO_SOUND), path);
        else os32_msg_printf(M_UNSUPPORTED, path, info.v_codec ? info.v_name : info.a_name);
    } else os32_out(os32_msg(M_OPEN_ERROR), path);
    close_media();
    return 1;
}

int src_media_info(const char *path)
{
    if (read_info(path, 0)) return 1;
    char detail[80];
    if (info.v_codec) {
        unsigned long fps = (info.v_fps1000 + 5) / 10;
        char audio[80] = "";
        if (info.a_codec) describe_audio(audio, sizeof(audio));
        snprintf(detail, sizeof(detail), "%s %lux%lu %lu.%02lufps%s%s",
                 info.v_name, info.v_w, info.v_h, fps / 100, fps % 100,
                 info.a_codec ? " + " : "", audio);
    } else describe_audio(detail, sizeof(detail));
    print_info(path, info.dur_ms, detail);
    close_media();
    return 0;
}

int src_media_open(const char *path, unsigned long flags, Source *s)
{
    if (read_info(path, flags)) return 1;
    int audio = info.a_codec && !info.a_why && !(flags & MEDIA_NOAUDIO);
    int video = info.v_codec && !info.v_why && !(flags & MEDIA_NOVIDEO);
    if (!audio) info.a_codec = 0;
    if (info.v_codec && info.v_why && !(flags & MEDIA_NOVIDEO))
        unsupported(path);
    if (video) {
        GX *g = screen_open();
        if (!g || media_video(media, g)) {
            os32_out("%s", os32_msg(M_NO_SCREEN));
            if (!audio) goto fail;
            video = 0;
        }
    }
    if (audio && out_open(info.a_hz / ((info.a_hz + 47999) / 48000))) {
        if (video) {
            close_media();
            return src_media_open(path, MEDIA_NOAUDIO, s);
        }
        os32_out("%s", os32_msg(M_NO_DEVICE));
        goto fail;
    }
    if (media_play(media)) {
        os32_out(os32_msg(M_OPEN_ERROR), path);
        goto fail;
    }
    if (video) watching = path;
    *s = (Source){step, pause_media, skip, seek_media, line, volume_media, close_media};
    return 0;
fail:
    close_media();
    return 1;
}
