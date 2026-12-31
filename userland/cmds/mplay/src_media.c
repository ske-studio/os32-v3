#include "mplay.h"
#include "os32_media.h"

static Media *media;
static MediaInfo info;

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
    return media_volume(media, cb);
}

static void describe(char *buf, unsigned cap)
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
    describe(detail, sizeof(detail));
    if (!info.dur_ms) snprintf(buf, cap, "%02lu:%02lu / --:--  %s", t / 60, t % 60, detail);
    else snprintf(buf, cap, "%02lu:%02lu / %02lu:%02lu  %s", t / 60, t % 60, end / 60, end % 60, detail);
    return 0;
}

static void close_media(void)
{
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
        else os32_msg_printf(M_UNSUPPORTED, path, info.a_name);
    } else os32_out(os32_msg(M_OPEN_ERROR), path);
    close_media();
    return 1;
}

int src_media_info(const char *path)
{
    if (read_info(path, 0)) return 1;
    char detail[80];
    describe(detail, sizeof(detail));
    print_info(path, info.dur_ms, detail);
    close_media();
    return 0;
}

int src_media_open(const char *path, unsigned long flags, Source *s)
{
    if (read_info(path, flags)) return 1;
    if (out_open(info.a_hz / ((info.a_hz + 47999) / 48000))) {
        os32_out("%s", os32_msg(M_NO_DEVICE));
    } else if (media_play(media)) {
        os32_out(os32_msg(M_OPEN_ERROR), path);
    } else {
        *s = (Source){step, pause_media, skip, seek_media, line, volume_media, close_media};
        return 0;
    }
    close_media();
    return 1;
}
