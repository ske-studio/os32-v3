/* Record the guest player's ordered register writes with short sndl accepts. */
#include "os32/sndl.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

int player_main(int, char **, KernelAPI *);
static uint64_t first, end;
static int polls, escape_after, drain_calls;
static const char *cwd(void) { static char path[512]; return getcwd(path, sizeof(path)); }
static int key(void) { return escape_after && ++polls >= escape_after ? 27 : -1; }
static i32 yield(void) { return 0; }
int sndl_init(KernelAPI *api) { return 0; }
int sndl_chip_open(const SNDL_ChipReq *rq, u32 *chip, SNDL_ChipGot *got)
{
    *chip = 1;
    got->backend = SNDL_SOFT;
    return 0;
}
int sndl_frame_window(u32 chip, uint64_t *f, uint64_t *e, u32 *hz)
{
    *f = first;
    *e = end = first + 512;
    *hz = 44100;
    return 0;
}
int sndl_frame_write(u32 chip, const SND2_RegW *w, u32 n, uint64_t frame)
{
    if (frame < first || frame >= end) return -1;
    if (n > 3) n = 3;
    for (u32 i = 0; i < n; ++i)
        printf("row %llu %u %u %u\n", (unsigned long long)frame, w[i].bank, w[i].reg, w[i].val);
    return n;
}
int sndl_frame_commit(u32 chip, uint64_t e)
{
    if (e <= first || e > end) return -1;
    first = e;
    return 0;
}
int sndl_frame_close(u32 chip, u32 how)
{
    if (how == SND2_CLOSE_ABORT) puts("abort");
    else if (!drain_calls++) return OS32_ERR_AGAIN;
    else puts("drain");
    return 0;
}
int sndl_chip_close(u32 chip) { abort(); }
int sndl_chip_write(u32 chip, const SND2_RegW *w, u32 n, u32 at) { abort(); }

int main(int argc, char **argv)
{
    KernelAPI api = {.kbd_trygetchar=key, .sys_getcwd=cwd, .sys_chdir=chdir, .sys_yield=yield};
    escape_after = atoi(argv[2]);
    return player_main(2, argv, &api);
}
