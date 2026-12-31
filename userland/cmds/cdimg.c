#include "os32api.h"
#include "os32_cd.h"
#include "msg/os32_msg.h"
#include "msg_cdimg.h"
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

int main(int argc, char **argv, KernelAPI *kapi)
{
    os32_msg_bind("app:cdimg", kapi->mem_alloc, MSG_CDIMG_BUF_BYTES);
    if (argc < 3 || !*argv[2] || argv[2][0] == '-') goto usage;
    if (argc == 3 && !strcmp(argv[1], "-l")) return do_list(argv[2]);
    if (argc != 4 || !*argv[3]) goto usage;
    if (!strcmp(argv[1], "-x") && argv[3][0] != '-')
        return do_extract(argv[2], argv[3]);
    if (!strcmp(argv[1], "-a") && !argv[3][1] && argv[3][0] >= '0' && argv[3][0] <= '3')
        return do_attach(argv[2], argv[3][0] - '0');

usage:
    os32_out("%s", os32_msg(M_USAGE));
    return 2;
}
