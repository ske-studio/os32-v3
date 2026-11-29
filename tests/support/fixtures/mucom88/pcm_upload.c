#define MUCOM_PLAYER
#define main guest_player
#include "userland/cmds/mucom/play.c"
#undef main
#include "userland/lib/snd/chip.c"
#define le32 wave_le32
#include "userland/lib/snd/fmvoice.c"
#include "tests/support/fixtures/fm_control/check.h"

static FmVoice voice;
static Event events[64];
static unsigned used;
static uint32_t time_us;
static unsigned char payload[OPNA_ADPCM_BYTES];
KernelAPI *sound_api;
u32 sndl_frame_owner;

static void *take(uint32_t bytes)
{
    check(bytes == sizeof(Event) && used < 64, "missing upload status");
    return &events[used++];
}
static void release(void *event) {}
static int now(u32 *lo, u32 *hi)
{
    if (!voice.pending && !voice.audio) used = 0;
    *lo = ++time_us;
    *hi = 0;
    return 0;
}
void synth_panic(void) { check(0, "OPNA panic"); __builtin_unreachable(); }

/* Replay sampl1's isolated G and K register writes through its first note. */
#define EMBED(name, path) \
    __asm__(".pushsection .rodata\n" #name ": .incbin \"" path "\"\n" #name "_end:\n.popsection"); \
    extern const unsigned char name[], name##_end[]
EMBED(pcm_bank, "lib/mucom88/mucompcm.bin");
EMBED(ref_rows, "tests/support/fixtures/mucom88/reference/sampl1.rows");
#define DRUM(key) EMBED(key, "lib/mucom88/rhythm/2608_" #key ".WAV")
DRUM(BD); DRUM(SD); DRUM(TOP); DRUM(HH); DRUM(TOM); DRUM(RIM);

static int read_wave(void *file, uint32_t pos, void *dst, uint32_t n)
{
    memcpy(dst, (const unsigned char *)file + pos, n);
    return n;
}
static unsigned char wave_storage[65536];
static unsigned wave_used;
static void *wave_alloc(uint32_t n)
{
    if (n == sizeof voice) return &voice;
    check(n <= sizeof wave_storage-wave_used, "wave storage");
    unsigned char *p = wave_storage+wave_used;
    wave_used += n;
    return p;
}

static int device_count(void) { return 1; }
static int device_info(u32 dev, SND2_DevInfo *info)
{
    *info = (SND2_DevInfo){.kind=SND2_KIND_PCM_OUT, .flags=SND2_DEV_FM_SOFT|SND2_DEV_SOFT_CPU};
    return 0;
}
static int caps(u32 dev, SND2_Caps *out, u32 bytes)
{
    *out = (SND2_Caps){.fmt_count=1, .fmt={{.rate=44100}}};
    return 0;
}
int sndl_soft_pcm_acquire(const SND2_Fmt *fmt) { return 0; }

static void first_note(struct player *p, int rhythm)
{
    const unsigned char *starts[] = {BD, SD, TOP, HH, TOM, RIM};
    const unsigned char *ends[] = {BD_end, SD_end, TOP_end, HH_end, TOM_end, RIM_end};
    SNDL_Sample files[6];
    for (unsigned i = 0; i < 6; ++i)
        files[i] = (SNDL_Sample){(void *)starts[i], ends[i]-starts[i], read_wave};
    SNDL_ChipReq req = {.size=sizeof req, .chip=SND2_CHIP_OPNA,
                        .need=rhythm ? SND2_CHF_RHYTHM : SND2_CHF_ADPCM};
    SNDL_ChipGot got;
    int bad = -1;
    check(!sndl_chip_open_rhythm(&req, &p->chip, &got, rhythm ? files : 0, &bad) &&
          got.backend == SNDL_SOFT && (got.flags & req.need) &&
          !!(got.flags & SND2_CHF_RHYTHM) == rhythm, "sampl1 chip setup");
    FmVoice *v = sndl_frame_voice(p->chip);
    v->mem.alloc = take;
    if (!rhythm)
        check(!upload_pcm(p, pcm_bank+1024, pcm_bank_end-pcm_bank-1024), "sampl1 PCM upload");
    for (const unsigned char *r = ref_rows; r+7 <= ref_rows_end && le32(r) <= 1; r += 7) {
        if (rhythm ? (!r[4] && r[5] >= 16 && r[5] <= 29) : (r[4] && r[5] <= 16))
            opna_write(v->state, 256*r[4]+r[5], r[6]);
    }
    unsigned char audio[1024];
    check(!opna_render(v->state, audio, 256), "sampl1 render");
    for (unsigned i=0; i<sizeof audio; ++i) if (audio[i]) return;
    check(0, rhythm ? "sampl1 G silent" : "sampl1 K silent");
}

void _start(void)
{
    static KernelAPI api = {.sys_time_now=now, .snd2_dev_count=device_count,
        .snd2_dev_info=device_info, .snd2_caps=caps, .mem_alloc=wave_alloc, .mem_free=release};
    sound_api = &api;
    struct player p = {.api=&api, .chip=1};
    voice.mem = (FmvMemory){take, release};
    slots[0] = (Chip){.id=1, .fm=&voice};
    check(!opna_init(voice.state, sizeof voice.state, voice.ram, sizeof voice.ram), "OPNA init");
    for (unsigned i = 0; i < sizeof payload; ++i)
        payload[i] = (i ^ (i >> 8) ^ (i >> 16)) + 1;
    check(!upload_pcm(&p, payload, sizeof payload), "upload failed");
    check(!voice.audio && !voice.pending, "missing upload status");
    check(!memcmp(payload, voice.ram, sizeof payload), "ADPCM RAM differs");
    first_note(&p, 0);
    first_note(&p, 1);
    passed();
}
