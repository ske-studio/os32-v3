#include "mplay.h"
#include "os32_cd.h"

static CD *cd;
static int has_previous;
static CD_Toc toc;
static unsigned audio[99], count;

static int step(unsigned long *wait)
{
    int rc = cdp_pump();
    if (rc) return rc;
    *wait = 0;
    return sndl_pump() ? OS32_ERR_IO : 2;
}

static int position(unsigned long *lba)
{
    unsigned number;
    if (cdp_pos(&number, lba)) return OS32_ERR_IO;
    for (unsigned i = 0; i < count; i++)
        if (toc.t[audio[i]].number == number) return i;
    return OS32_ERR_IO;
}

static int skip(int dir)
{
    unsigned long lba;
    int i = position(&lba);
    if (i < 0) return i;
    if (dir > 0) {
        if (++i == count) return 0;
    } else if (i) i--;
    else if (has_previous) return 0;
    return cdp_seek(toc.t[audio[i]].number) ? OS32_ERR_IO : 1;
}

static int seek_cd(int relative, long ms)
{
    unsigned long base = toc.t[audio[0]].start;
    if (relative && position(&base) < 0) return OS32_ERR_IO;
    long long target = base + ms * 75LL / 1000;
    for (unsigned i = 0; i < count; i++) {
        CD_Track *t = &toc.t[audio[i]];
        if (target < t->start) target = t->start;
        if (target < t->start + t->length)
            return cdp_seek_to(target) ? OS32_ERR_IO : 1;
    }
    return 0;
}

static int line(char *buf, unsigned cap)
{
    unsigned long lba;
    int i = position(&lba);
    if (i < 0) return i;
    CD_Track *t = &toc.t[audio[i]];
    unsigned long sec = lba > t->start ? (lba - t->start) / 75 : 0;
    unsigned long end = t->length / 75;
    snprintf(buf, cap, "%s %02u/%02lu  %02lu:%02lu / %02lu:%02lu",
             os32_msg(M_TRACK), t->number, toc.tracks, sec / 60, sec % 60, end / 60, end % 60);
    return 0;
}

static void close_cd(void)
{
    cdp_stop();
    cd_close(cd);
}

static int read_toc(const char *path, unsigned first, unsigned last)
{
    int rc = cd_open(path, &cd);
    if (rc) {
        if (rc == OS32_ERR_NOSYS) play_error(M_UNSUPPORTED, path, "CD");
        else play_error(M_OPEN_ERROR, path);
        return 1;
    }
    cd_toc(cd, &toc);
    count = 0;
    for (unsigned i = 0; i < toc.tracks; i++) {
        CD_Track *t = &toc.t[i];
        if (t->kind == CD_AUDIO && t->number >= first && (!last || t->number <= last))
            audio[count++] = i;
    }
    if (count) return 0;
    play_error(M_NO_AUDIO);
    cd_close(cd);
    return 1;
}

int src_cd_info(const char *path, unsigned first, unsigned last)
{
    if (read_toc(path, first, last)) return 1;
    unsigned long frames = 0;
    for (unsigned i = 0; i < count; i++) frames += toc.t[audio[i]].length;
    char detail[80];
    snprintf(detail, sizeof(detail), "CD %s %u / %lu", os32_msg(M_AUDIO_TRACKS), count, toc.tracks);
    print_info(path, frames * 1000ULL / 75, detail);
    cd_close(cd);
    return 0;
}

int src_cd_open(const char *path, unsigned first, unsigned last, int repeat, int previous, Source *s)
{
    if (read_toc(path, first, last)) return 1;
    has_previous = previous;
    if (out_open(44100)) play_error(M_NO_DEVICE);
    else if (cdp_start(cd, toc.t[audio[0]].number, toc.t[audio[count - 1]].number,
                       repeat ? CDP_REPEAT : 0)) play_error(M_READ_ERROR, path);
    else {
        *s = (Source){step, cdp_pause, skip, seek_cd, line, cdp_volume, close_cd};
        return 0;
    }
    cd_close(cd);
    return 1;
}
