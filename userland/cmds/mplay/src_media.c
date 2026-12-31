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
    return 0;  // A WAV occupies one playlist entry.
}

static int line(char *buf, unsigned cap)
{
    unsigned long ms;
    if (media_pos(media, &ms)) return OS32_ERR_IO;
    unsigned long t = ms / 1000, end = info.dur_ms / 1000;
    snprintf(buf, cap, "%02lu:%02lu / %02lu:%02lu  %s %lu.%lukHz %luch %lukbps",
             t / 60, t % 60, end / 60, end % 60, info.a_name,
             info.a_hz / 1000, info.a_hz / 100 % 10, info.a_ch, info.bitrate / 1000);
    return 0;
}

static void close_media(void)
{
    media_close(media);
    media = 0;
}

int src_media_open(const char *path, unsigned long flags, Source *s)
{
    int rc = media_open(path, flags, &media);
    info.size = sizeof(info);
    if (media) media_info(media, &info);
    if (!rc && out_open(info.a_hz / ((info.a_hz + 47999) / 48000))) {
        os32_out("%s", os32_msg(M_NO_DEVICE));
    } else if (rc == OS32_ERR_NOSYS) {
        if (!info.cpu_ok) os32_out("%s", os32_msg(M_CPU));
        else os32_msg_printf(M_UNSUPPORTED, path, info.a_name);
    } else if (rc || media_play(media)) {
        os32_out(os32_msg(M_OPEN_ERROR), path);
    } else {
        *s = (Source){step, pause_media, skip, line, close_media};
        return 0;
    }
    close_media();
    return 1;
}
