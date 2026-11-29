#include "sndl.h"
#include "os32_sndl_table.h"
#include "../fm_control/check.h"

static struct { OS32ShlibHeader header; u32 entries[25]; } image;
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
    static const unsigned char byte = 0xa5;
    for (unsigned n = 19; n <= 25; ++n) {
        image.header.nfunc = n;
        check(sndl_frame_window(1,0,0,0) == (n > 19 ? 19 : OS32_ERR_NOSYS), "window length");
        check(sndl_frame_write(1,0,0,0) == (n > 20 ? 20 : OS32_ERR_NOSYS), "write length");
        check(sndl_frame_commit(1,0) == (n > 21 ? 21 : OS32_ERR_NOSYS), "commit length");
        check(sndl_adpcm_write(1,&byte,1) == (n > 24 ? 24 : OS32_ERR_NOSYS), "ADPCM entry length");
        check(sndl_frame_close(1,1) == (n > 22 ? 22 : OS32_ERR_NOSYS), "close length");
    }
    passed();
}
