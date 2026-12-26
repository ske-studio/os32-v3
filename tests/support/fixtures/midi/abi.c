#include "sndl.h"
#include "sdk/sndl/stub.c"

static KernelAPI api;
KernelAPI *kapi = &api;
static i32 absent(const char *req, u32 n) { return OS32_ERR_HOSTDOWN; }
static u32 now(void) { return 0; }

static int test(void)
{
    const OS32ShlibHeader *hdr = (void *)library.base;
    if (hdr->nfunc != 32 || hdr->version != 1 || SNDL_V1_MIN_ENTRIES != 10) return 1;
    api.host_open = absent;
    api.get_tick = now;
    if (sndl_init(kapi) || sndl_chip_close(0) != OS32_ERR_INVAL) return 1;
    SND2_Fmt fmt = {22050, 16, 1, SND2_ENC_S16LE, 0};
    short tone[] = {4096, -4096}, out[4] = {0};
    u32 voice, buffer;
    if (sndl_voice_new(&fmt, &voice) ||
        sndl_voice_submit(voice, tone, sizeof tone, 0, &buffer) ||
        sndl_voice_set(voice, fmt.rate, 0, 0) || sndl_voice_play(voice) ||
        sndl_render(out, 2, fmt.rate)) return 1;
    for (int i = 0; i < 4; i++)
        if (out[i] != tone[i / 2]) return 1;
    int rc[] = {sndl_midi_count(), sndl_midi_info(0, 0), sndl_midi_open(0, 0),
                sndl_midi_short(0, 0, 0), sndl_midi_long(0, 0, 0),
                sndl_midi_reset(0), sndl_midi_close(0)};
    for (int i = 0; i < 7; ++i) {
        if (rc[i] != (i ? OS32_ERR_INVAL : 0)) return 1;
    }
    return 0;
}

extern const u8 packed[], packed_end[];
extern u8 sound[];
extern u32 load_original(const u8 *, const u8 *, int, u8 *);

void _start(void)
{
    library.base = load_original(packed, packed_end, 1, sound);
    int rc = test();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
