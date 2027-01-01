#include "mplay.h"
#include "os32_media.h"

static Media *media;
static MediaInfo info;
static unsigned shown, dropped;
static const char *playing;
static int watching;
static int refused;
static int settling;
static long owed;

void src_media_summary(void)
{
    if (dropped) os32_msg_printf(M_DROPPED, dropped, shown + dropped);
}

static int pause_media(int on)
{
    return media_pause(media, on);
}

static int skip(int dir)
{
    return 0;
}

static unsigned long shown_frames(void)
{
    /* Keep the audio selection made by src_media_open (including -v). */
    MediaInfo current = {.size = sizeof(current)};
    media_info(media, &current);
    return current.shown;
}

static int seek_media(int relative, long ms)
{
    if (relative && settling) {
        owed += ms;
        return 1;
    }
    unsigned long pos = 0;
    if (relative && media_pos(media, &pos)) return OS32_ERR_IO;
    if (!info.v_codec && info.dur_ms && pos > info.dur_ms) pos = info.dur_ms;  /* 長さは見積もりの事がある */
    long long target = (long long)pos + ms;
    if (target < 0) target = 0;
    if (!info.v_codec && info.dur_ms && target >= info.dur_ms) return 0;
    int rc = media_seek(media, target, NULL);
    if (!rc && watching) {
        settling = 1;
        info.shown = shown_frames();
    }
    return !rc || rc == OS32_ERR_NOSYS ? 1 : rc;
}

static int step(unsigned long *wait)
{
    int rc = media_step(media, wait);
    if (rc == OS32_ERR_NOSYS) refused = 1;
    if (!settling) return rc;
    if (!rc && shown_frames() == info.shown) return 0;

    settling = 0;
    long ms = owed;
    owed = 0;
    if (rc < 0 || rc == 1 || !ms) return rc;
    rc = seek_media(1, ms);
    return rc < 0 ? rc : 0;
}

static int volume_media(long cb)
{
    return info.a_codec ? media_volume(media, cb) : 0;
}

static void describe_audio(char *buf, unsigned cap)
{
    if (info.a_why) {
        snprintf(buf, cap, "%s", info.a_name);
        return;
    }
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

static int reasons(const char *path, unsigned long flags)
{
    unsigned v = flags & MEDIA_NOVIDEO ? 0 : info.v_why;
    unsigned a = flags & MEDIA_NOAUDIO ? 0 : info.a_why;
    if (v == MW_PROFILE) play_error(M_BASELINE);
    if (v == MW_SIZE) play_error(M_TOO_LARGE);
    for (int missing = 0; missing <= 1; missing++) {
        int video = v && v != MW_PROFILE && v != MW_SIZE && (v == MW_NOTBUILT) == missing;
        int audio = a && (a == MW_NOTBUILT) == missing;
        if (!video && !audio) continue;
        char names[48];
        snprintf(names, sizeof(names), "%s%s%s", video ? info.v_name : "",
                 video && audio ? (missing ? os32_msg(M_CODEC_JOIN) : " + ") : "",
                 audio ? info.a_name : "");
        if (missing) play_error(M_NOTBUILT, names);
        else unsupported(path, names);
    }
    return v || a;
}

static void close_media(void)
{
    if (media && !media_info(media, &info)) {
        shown += info.shown;
        dropped += info.dropped;
        if (watching && info.v_why) reasons(playing, MEDIA_NOAUDIO);
        if (refused) unsupported(playing, watching ? info.v_name : info.container);
    }
    playing = NULL;
    watching = 0;
    refused = 0;
    settling = 0;
    owed = 0;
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
        if (!info.cpu_ok) play_error(M_CPU);
        else if ((flags & MEDIA_NOAUDIO) && !info.v_codec) play_error(M_NO_VIDEO, path);
        else if ((flags & MEDIA_NOVIDEO) && !info.a_codec) play_error(M_NO_SOUND, path);
        else if (!reasons(path, flags))
            unsupported(path, *info.v_name ? info.v_name : info.container);
    } else if (rc == OS32_ERR_NOSPC) play_error(M_PLAY_MEMORY);
    else play_error(M_OPEN_ERROR, path);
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
        if (!info.v_w)
            snprintf(detail, sizeof(detail), "%s%s%s", info.v_name,
                     info.a_codec ? " + " : "", audio);
        else snprintf(detail, sizeof(detail), "%s %lux%lu %lu.%02lufps%s%s",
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
    if (video) {
        GX *g = screen_open(media, info.v_w);
        int rc = g ? media_video(media, g) : OS32_ERR_IO;
        if (rc == OS32_ERR_NOSPC) {
            play_error(M_PLAY_MEMORY);
            goto fail;
        }
        if (rc) {
            play_error(M_NO_SCREEN);
            if (!audio) goto fail;
            video = 0;
        }
    }
    reasons(path, flags);
    if (audio && out_open(info.a_hz / ((info.a_hz + 47999) / 48000))) {
        if (video) {
            close_media();
            return src_media_open(path, MEDIA_NOAUDIO, s);
        }
        play_error(M_NO_DEVICE);
        goto fail;
    }
    if (media_play(media)) {
        play_error(M_OPEN_ERROR, path);
        goto fail;
    }
    playing = path;
    watching = video;
    *s = (Source){step, pause_media, skip, seek_media, line, volume_media, close_media};
    return 0;
fail:
    close_media();
    return 1;
}
