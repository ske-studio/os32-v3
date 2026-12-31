#include "os32api.h"
#include "os32_cd.h"
#include "sndl.h"
#include "msg/os32_msg.h"
#include "msg_cdplay.h"
#include "rt/out.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

extern KernelAPI *kapi;
int os32_crt_open_flags = KAPI_O_LARGEFILE;

static int open_image(const char *path, CD **cd, CD_Toc *toc)
{
    int rc = cd_open(path, cd);
    if (!rc) return cd_toc(*cd, toc);
    os32_out("%s", rc == OS32_ERR_NOSYS ? os32_msg(M_UNSUPPORTED) : os32_msg(M_OPEN_ERROR));
    return 1;
}

static int do_list(const char *path)
{
    CD *cd;
    CD_Toc toc;
    if (open_image(path, &cd, &toc)) return 1;
    os32_out("%s", os32_msg(M_HEADING));
    for (unsigned i = 0; i < toc.tracks; i++) {
        CD_Track *t = &toc.t[i];
        const char *kind = t->kind == CD_AUDIO ? os32_msg(M_AUDIO) :
                           t->kind == CD_MODE1 ? "MODE1" : "MODE2";
        unsigned long a = t->start, b = t->length;
        char line[96];
        snprintf(line, sizeof(line), "%02u %3u %s%s %02lu:%02lu:%02lu %02lu:%02lu:%02lu %lu\n",
                 t->number, t->session, kind, strlen(kind) == 6 ? " " : "",
                 a / 4500, a / 75 % 60, a % 75, b / 4500, b / 75 % 60, b % 75, a);
        os32_out("%s", line);
    }
    cd_close(cd);
    return 0;
}

static int do_attach(const char *path, int slot)
{
    CD *cd;
    OS32_LoopCdMap map;
    char name[OS32_MAX_PATH];
    if (cd_open(path, &cd)) return 2;
    int rc = cd_data_map(cd, name, sizeof(name), &map);
    cd_close(cd);
    if (rc) return rc == OS32_ERR_NOSYS ? 5 : 2;
    return -kapi->loop_attach_cd(name, slot, &map);
}

static int do_extract(const char *path, const char *output)
{
    CD *cd;
    CD_Toc toc;
    if (open_image(path, &cd, &toc)) return 1;
    if (!toc.data_end) {
        os32_out("%s", os32_msg(M_NO_DATA));
        cd_close(cd);
        return 1;
    }
    FILE *fp = fopen(output, "rb");
    if (fp) {  /* 入力の像を指した時に消さない */
        fclose(fp);
        os32_out("%s", os32_msg(M_EXISTS));
        cd_close(cd);
        return 1;
    }
    void *buf = malloc(32 * 2048);
    fp = buf ? fopen(output, "wb") : NULL;
    int failed = !fp;
    for (unsigned long x = 0; !failed && x < toc.data_end;) {
        unsigned long n = toc.data_end - x;
        if (n > 32) n = 32;
        if (cd_read_data(cd, x, n, buf)) failed = 2;
        else if (fwrite(buf, 2048, n, fp) != n) failed = 1;
        x += n;
    }
    if (fp && fclose(fp) && !failed) failed = 1;
    if (fp && failed) kapi->sys_unlink(output);
    free(buf);
    cd_close(cd);
    if (failed) os32_out("%s", failed == 2 ? os32_msg(M_READ_ERROR) : os32_msg(M_WRITE_ERROR));
    return !!failed;
}

static int do_play(const char *path, unsigned first, unsigned last, unsigned long flags)
{
    CD *cd;
    CD_Toc toc;
    if (open_image(path, &cd, &toc)) return 1;
    unsigned audio[99], count = 0;
    for (unsigned i = 0; i < toc.tracks; i++) {
        CD_Track *t = &toc.t[i];
        if (t->kind == CD_AUDIO && t->number >= first && (!last || t->number <= last))
            audio[count++] = i;
    }
    if (!count) {
        os32_out("%s", os32_msg(M_NO_AUDIO));
        cd_close(cd);
        return 1;
    }
    SND2_Fmt fmt = {44100, 16, 2, SND2_ENC_S16LE, 0};
    if (sndl_init(kapi) || sndl_open(&fmt, 512, 7)) {
        os32_out("%s", os32_msg(M_NO_DEVICE));
        cd_close(cd);
        return 1;
    }
    int rc = cdp_start(cd, toc.t[audio[0]].number, toc.t[audio[count - 1]].number, flags);
    int started = !rc, paused = 0, drain = 0;
    unsigned shown = 0;
    unsigned long second = 0;
    while (!rc) {
        rc = cdp_pump();
        if (rc == 1) {
            drain = 1;
            rc = 0;
            break;
        }
        if (rc) break;
        rc = sndl_pump();
        if (rc) break;
        int key = kapi->kbd_trygetchar();
        if (key == 'q' || key == 27) break;
        unsigned number, i = 0;
        unsigned long lba;
        rc = cdp_pos(&number, &lba);
        if (rc) break;
        while (toc.t[audio[i]].number != number) i++;
        if (key == ' ') {
            paused = !paused;
            rc = cdp_pause(paused);
            shown = 0;
        } else if (key == 'n' || key == 'p') {
            if (key == 'p') {
                if (i) i--;
            } else if (++i == count) {
                if (!(flags & CDP_REPEAT)) break;
                i = 0;
            }
            number = toc.t[audio[i]].number;
            lba = toc.t[audio[i]].start;
            rc = cdp_seek(number);
            shown = 0;
        }
        if (rc) break;
        CD_Track *t = &toc.t[audio[i]];
        unsigned long elapsed = lba > t->start ? (lba - t->start) / 75 : 0, length = t->length / 75;
        if (shown != number || second != elapsed) {
            char line[96];
            snprintf(line, sizeof(line), "\r[%s] %02u/%02lu  %02lu:%02lu / %02lu:%02lu   ",
                     paused ? os32_msg(M_PAUSED) : os32_msg(M_PLAYING), number, toc.tracks,
                     elapsed / 60, elapsed % 60, length / 60, length % 60);
            os32_out("%s", line);
            shown = number;
            second = elapsed;
        }
        kapi->sys_yield();
        kapi->sys_halt();
    }
    if (started) cdp_stop();
    if (sndl_close(drain ? SND2_CLOSE_DRAIN : SND2_CLOSE_ABORT)) rc = OS32_ERR_IO;
    cd_close(cd);
    if (started) os32_out("\n");
    if (rc) os32_out("%s", os32_msg(M_READ_ERROR));
    return !!rc;
}

static unsigned track(const char *s, char **end)
{
    if (*s < '0' || *s > '9') return 0;
    unsigned long n = strtoul(s, end, 10);
    return n <= 99 ? n : 0;
}

int main(int argc, char **argv, KernelAPI *kapi)
{
    unsigned first = 0, last = 0;
    unsigned long flags = 0;

    os32_msg_bind("app:cdplay", kapi->mem_alloc, MSG_CDPLAY_BUF_BYTES);
    if (argc < 2 || !*argv[1]) goto usage;
    if (argv[1][0] == '-') {
        if (argc < 3 || !*argv[2] || argv[2][0] == '-') goto usage;
        if (argc == 3 && !strcmp(argv[1], "-l")) return do_list(argv[2]);
        if (argc != 4 || !*argv[3]) goto usage;
        if (!strcmp(argv[1], "-x") && argv[3][0] != '-')
            return do_extract(argv[2], argv[3]);
        if (!strcmp(argv[1], "-a") && !argv[3][1] && argv[3][0] >= '0' && argv[3][0] <= '3')
            return do_attach(argv[2], argv[3][0] - '0');
        goto usage;
    }
    if (!strcmp(argv[argc - 1], "-r")) {
        flags = CDP_REPEAT;
        argc--;
    }
    if (argc > 3) goto usage;
    if (argc == 3) {
        char *end;
        first = track(argv[2], &end);
        if (!first) goto usage;
        last = *end == '-' ? track(end + 1, &end) : first;
        if (last < first || *end) goto usage;
    }
    return do_play(argv[1], first, last, flags);

usage:
    os32_out("%s", os32_msg(M_USAGE));
    return 2;
}
