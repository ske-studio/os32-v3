#define MUCOM_PLAYER
#include "userland/cmds/mucom/play.c"
#include "sys/hal/sound/snd2_int.h"

extern u8 song[], song_end[];
extern int key(void);
static i32 idle(void) { return 0; }
void *malloc(size_t n)
{
    static _Alignas(16) u8 state[262144];
    return n <= sizeof state ? state : NULL;
}
void free(void *p) {}
const char *mucom_stdout(unsigned long id, const char *en) { return en; }
int puts(const char *s) { return 0; }
int printf(const char *fmt, ...) { return 0; }
int snprintf(char *buf, size_t size, const char *fmt, ...) { return 0; }
int sndl_chip_open(const SNDL_ChipReq *r, u32 *h, SNDL_ChipGot *g) { return -1; }
int sndl_chip_write(u32 h,const SND2_RegW *w,u32 n,u32 at) { return -1; }
int sndl_chip_read(u32 h,u32 bank,u32 what,u32 reg) { return -1; }
int sndl_chip_close(u32 h) { return -1; }

int play(u32 dev)
{
    KernelAPI api = {.kbd_trygetchar=key, .sys_yield=idle,
        .snd2_chip_caps=snd2_chip_caps, .snd2_chip_open=snd2_chip_open,
        .snd2_chip_write=snd2_chip_write, .snd2_chip_read=snd2_chip_read,
        .snd2_chip_run=snd2_chip_run, .snd2_chip_reset=snd2_chip_reset,
        .snd2_chip_close=snd2_chip_close};
    return play_mub(song, song_end-song, &api, &(struct sound_devices){.soft_dev=dev});
}
