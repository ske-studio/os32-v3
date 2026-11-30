#include "sndl.h"
#include "os32_sndl_table.h"
#include "../fm_control/check.h"

static struct { OS32ShlibHeader header; u32 entries[SNDL_NFUNC]; } image;
#undef SNDL_BASE
#define SNDL_BASE (&image.header)
#include "sdk/sndl/stub.c"

static KernelAPI api;
KernelAPI *kapi = &api;
static int bind(KernelAPI *k) { return k != kapi; }
static int window(u32 h, uint64_t *f, uint64_t *e, u32 *hz) { return 19; }
static int write_regs(u32 h, const SND2_RegW *w, u32 n, uint64_t f) { return 20; }
static int commit(u32 h, uint64_t e) { return 21; }
static int close_voice(u32 h, u32 how) { return 22; }

static int adpcm_write(u32 h, const unsigned char *data, u32 n)
{
    return h == 1 && n == 1 && data && data[0] == 0xa5 ? 24 : -1;
}

static int begin(u32 chip, u32 *rate) { *rate = 22050; return chip == 1 ? 0 : -1; }
static int sync_write(u32 chip, u32 reg, u32 value) { return reg == 0x110 && value == 8 ? 4 : -1; }
static int sync_read(u32 chip, u32 reg, u32 status, u32 *value)
{ *value = 6; return reg == 256 && status == 1 ? 0 : -1; }
static int render(u32 chip, unsigned char *pcm, u32 room, u32 *samples, u32 *frames)
{ *samples = 1; *frames = 0; return room == 256 && pcm ? 2 : -1; }
static int submit(u32 chip, const unsigned char *pcm, u32 count)
{ return pcm && count == 256 ? 37 : -1; }

void _start(void)
{
    image.header.magic = OS32_SHLIB_MAGIC;
    image.header.version = SNDL_TABLE_VERSION;
    image.header._rsvd[0] = OS32_SHLIB_PROTOCOL;
    image.entries[SNDL_E_INIT] = (u32)bind;
    image.entries[19] = (u32)window;
    image.entries[20] = (u32)write_regs;
    image.entries[21] = (u32)commit;
    image.entries[22] = (u32)close_voice;
    image.entries[24] = (u32)adpcm_write;
    image.entries[25] = (u32)begin;
    image.entries[26] = (u32)sync_write;
    image.entries[27] = (u32)sync_read;
    image.entries[28] = (u32)render;
    image.entries[29] = (u32)submit;
    static const unsigned char byte = 0xa5;
    for (unsigned n = 19; n <= SNDL_NFUNC; ++n) {
        image.header.nfunc = n;
        unsigned char pcm[1024];
        u32 hz = 0, val = 0, samples = 0, frames = 1;
        check(sndl_clock_begin(1,&hz) == (n > 25 ? 0 : OS32_ERR_NOSYS) &&
              hz == (n > 25 ? 22050 : 0), "clock begin slot");
        check(sndl_sync_write(1,0x110,8) == (n > 26 ? 4 : OS32_ERR_NOSYS), "clock write slot");
        check(sndl_sync_read(1,256,1,&val) == (n > 27 ? 0 : OS32_ERR_NOSYS) &&
              val == (n > 27 ? 6 : 0), "clock read slot");
        check(sndl_clock_render(1,pcm,256,&samples,&frames) == (n > 28 ? 2 : OS32_ERR_NOSYS) &&
              samples == (n > 28) && frames == (n <= 28), "clock render slot");
        check(sndl_clock_submit(1,pcm,256) == (n > 29 ? 37 : OS32_ERR_NOSYS), "clock submit slot");
        check(sndl_frame_window(1,0,0,0) == (n > 19 ? 19 : OS32_ERR_NOSYS), "window length");
        check(sndl_frame_write(1,0,0,0) == (n > 20 ? 20 : OS32_ERR_NOSYS), "write length");
        check(sndl_frame_commit(1,0) == (n > 21 ? 21 : OS32_ERR_NOSYS), "commit length");
        check(sndl_adpcm_write(1,&byte,1) == (n > 24 ? 24 : OS32_ERR_NOSYS), "ADPCM entry length");
        check(sndl_frame_close(1,1) == (n > 22 ? 22 : OS32_ERR_NOSYS), "close length");
    }
    passed();
}
