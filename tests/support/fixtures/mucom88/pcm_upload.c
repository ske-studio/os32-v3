#define MUCOM_PLAYER
#define main guest_player
#include "userland/cmds/mucom/play.c"
#undef main
#include "userland/lib/snd/chip.c"
#define le32 wave_le32
#include "userland/lib/snd/fmvoice.c"
#include "tests/support/fixtures/fm_control/check.h"

#include "os32_sndl_table.h"
static struct { OS32ShlibHeader header; u32 entries[SNDL_NFUNC]; }
    resident __attribute__((section(".sndl_test")));
KernelAPI *kapi;
static int bind(KernelAPI *api) { return api != kapi; }
int public_adpcm_write(u32, const unsigned char *, u32);

int puts(const char *msg) { check(0, msg); return -1; }
static FmVoice voice;
static Event events[64];
static unsigned used;
static uint32_t time_us;
static unsigned char payload[OPNA_ADPCM_BYTES];
KernelAPI *sound_api;
u32 sndl_frame_owner;

static unsigned cancel_poll;
static int key(void) { return cancel_poll && !--cancel_poll ? 27 : -1; }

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

/* Fixed reference writes and shipped samples. */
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
static unsigned wave_used, live_blocks, fail_pcm;
static void wave_release(void *block)
{
    if (block == &voice || ((uintptr_t)block >= (uintptr_t)wave_storage &&
                            (uintptr_t)block < (uintptr_t)wave_storage + sizeof wave_storage))
        --live_blocks;
}
static void *wave_alloc(uint32_t n)
{
    ++live_blocks;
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
    *out = (SND2_Caps){.fmt_count=1, .fmt={{.rate=22050}}};
    return 0;
}
int sndl_soft_pcm_acquire(const SND2_Fmt *fmt) { return fail_pcm ? -1 : 0; }

int sndl_frame_claim(u32 handle) { sndl_frame_owner = handle; return 0; }
u32 sndl_pcm_rate(void) { return 22050; }

enum { G = 1, K = 2 };
static unsigned char audio[4][2][1024];

static unsigned char buffer[1024];
static void render_notes(struct player *p, unsigned parts)
{
    const unsigned char *starts[] = {BD, SD, TOP, HH, TOM, RIM};
    const unsigned char *ends[] = {BD_end, SD_end, TOP_end, HH_end, TOM_end, RIM_end};
    SNDL_Sample files[6];
    for (unsigned i = 0; i < 6; ++i)
        files[i] = (SNDL_Sample){(void *)starts[i], ends[i]-starts[i], read_wave};
    wave_used = 0;
    SNDL_ChipReq req = {.size=sizeof req, .chip=SND2_CHIP_OPNA,
                        .need=SND2_CHF_RHYTHM | SND2_CHF_ADPCM};
    SNDL_ChipGot got;
    int bad = -1;
    if (!parts) {
        unsigned length = files[5].length;
        files[5].length = 1;
        check(sndl_chip_open_rhythm(&req, &p->chip, &got, files, &bad) && bad == 5 &&
              wave_used && !live_blocks, "late WAV failure leaked");
        files[5].length = length;
        wave_used = 0;
        fail_pcm = 1;
        check(sndl_chip_open_rhythm(&req, &p->chip, &got, files, &bad) &&
              wave_used && !live_blocks, "PCM open failure leaked");
        fail_pcm = 0;
        return;
    }
    check(!sndl_chip_open_rhythm(&req, &p->chip, &got, files, &bad) &&
          got.backend == SNDL_SOFT && (got.flags & req.need) == req.need, "sampl1 chip setup");
    FmVoice *v = sndl_frame_voice(p->chip);
    check(!sndl_clock_begin(p->chip, &p->hz), "sampl1 clock begin");
    check(!upload_pcm(p, pcm_bank+1024, pcm_bank_end-pcm_bank-1024), "sampl1 PCM upload");
    const unsigned char *r = ref_rows;
    for (unsigned tick = 0; tick <= 6145; ++tick) {
        /* Isolate the attack at each end of the reference. */
        unsigned frames = tick == 1 || tick == 6145 ? 256 : 1;
        used = 0;
        for (; r+7 <= ref_rows_end && le32(r) == tick; r += 7) {
            int drum = !r[4] && r[5] >= 16 && r[5] <= 29;
            int pcm = r[4] && r[5] <= 16;
            if (((parts & G) && drum) || ((parts & K) && pcm)) {
                check(sndl_sync_write(p->chip, 256u*r[4]+r[5], r[6]) >= 0, "sync write");
            }
        }
        for (unsigned filled = 0; filled < frames;) {
            u32 used_samples, produced;
            check(sndl_clock_render(p->chip, buffer + 4*filled, frames - filled,
                                    &used_samples, &produced) >= 0 && produced, "sampl1 render");
            filled += produced;
        }
        if (frames == 256) memcpy(audio[parts][tick != 1], buffer, sizeof buffer);
    }
    sndl_frame_owner = 0;
    fmv_delete(v);
    check(!live_blocks, "frame storage leaked");
    *lookup(p->chip) = (Chip){0};

}

/* Force both address comparators and exercise the planar data port. A final
 * single register write makes the bulk call's resulting address observable. */
static void compare_ports(void)
{
    static unsigned char reference[OPNA_ADPCM_BYTES];
    for (unsigned planar = 0; planar <= 2; planar += 2) {
        unsigned status[2];
        for (unsigned bulk = 0; bulk <= 1; ++bulk) {
            memset(voice.ram, 0, sizeof voice.ram);
            check(!opna_init(voice.state, sizeof voice.state, voice.ram, sizeof voice.ram),
                  "port init");
            opna_write(voice.state, 0x101, planar);
            opna_write(voice.state, 0x102, 2);
            opna_write(voice.state, 0x104, 3);
            opna_write(voice.state, 0x10c, 7);
            opna_write(voice.state, 0x110, 0);
            opna_write(voice.state, 0x100, 0x60);
            unsigned before = time_us;
            if (bulk) {
                check(!public_adpcm_write(1, 0, 0), "empty upload");
                check(!public_adpcm_write(1, payload, 135), "boundary upload");
            } else {
                for (unsigned i = 0; i < 135; ++i)
                    opna_write(voice.state, 0x108, payload[i]);
            }
            check(before == time_us && !voice.audio && !voice.pending, "upload scheduled");
            opna_write(voice.state, 0x108, 0xe5);
            opna_status(voice.state, 1, &status[bulk]);
            if (!bulk) memcpy(reference, voice.ram, sizeof reference);
            else check(!memcmp(reference, voice.ram, sizeof reference), "port boundary RAM");
        }
        check(status[0] == status[1], "port boundary status");
    }
}

/* Linear addresses are in groups of four bytes. Start at byte 8 and
 * consume one data-port byte so the bulk call starts inside a group. */
static void setup_port(unsigned stop, unsigned limit)
{
    check(!opna_init(voice.state, sizeof voice.state, voice.ram, sizeof voice.ram),
          "direct port init");
    memset(voice.ram, 0, sizeof voice.ram);
    opna_write(voice.state, 0x101, 0);
    opna_write(voice.state, 0x102, 2);
    opna_write(voice.state, 0x104, stop);
    opna_write(voice.state, 0x10c, limit);
    opna_write(voice.state, 0x110, 0);
    opna_write(voice.state, 0x100, 0x60);
    opna_write(voice.state, 0x108, 0x55);
}

static unsigned port_status(void)
{
    unsigned status;
    check(!opna_status(voice.state, 1, &status), "direct port status");
    return status;
}

static void comparator_ends(void)
{
    for (unsigned stop = 0; stop <= 1; ++stop) {
        setup_port(stop ? 3 : 7, stop ? 7 : 3);
        check(!public_adpcm_write(1, payload, 7), "linear port upload");
        check(!memcmp(voice.ram + 9, payload, 7), "linear port data");
        check((port_status() & 4) == 4 * stop, "linear comparator EOS");
        opna_write(voice.state, 0x108, 0xe5);
        check(voice.ram[stop ? 16 : 0] == 0xe5, "linear comparator position");
    }
}

static void direct_upload(void)
{
    static unsigned char oversized[256 * 1024 + 1];
    static unsigned char expected[OPNA_ADPCM_BYTES];
    setup_port(3, 7);
    opna_write(voice.state, 0x102, 0);
    opna_write(voice.state, 0x10c, 0xff);
    opna_write(voice.state, 0x10d, 0xff);
    check(!public_adpcm_write(1, payload, 256 * 1024), "direct full upload");
    check(!memcmp(voice.ram, payload, sizeof payload), "direct full RAM");

    slots[1] = (Chip){.id=2, .hw=1};
    enum { OVERSIZED, WRONG_MODE, EMPTY_WRONG_MODE, PENDING, AUDIO, FRAME, HARDWARE };
    for (unsigned reason = OVERSIZED; reason <= HARDWARE; ++reason) {
        setup_port(3, 7);
        int wrong_mode = reason == WRONG_MODE || reason == EMPTY_WRONG_MODE;
        if (wrong_mode) opna_write(voice.state, 0x100, 0);
        if (reason == PENDING) voice.pending = events;
        if (reason == AUDIO) voice.audio = events;
        if (reason == FRAME) sndl_frame_owner = 1;

        unsigned status = port_status();
        memcpy(expected, voice.ram, sizeof expected);
        unsigned count = reason == OVERSIZED ? sizeof oversized : 7;
        int rc = public_adpcm_write(reason == HARDWARE ? 2 : 1,
                                  oversized, reason == EMPTY_WRONG_MODE ? 0 : count);
        check(rc == (reason >= PENDING && reason <= FRAME ? OS32_ERR_BUSY : OS32_ERR_INVAL),
              "direct upload rejection");
        check(!memcmp(expected, voice.ram, sizeof expected), "rejected upload RAM");
        check(port_status() == status, "rejected upload status");
        voice.pending = voice.audio = 0;
        sndl_frame_owner = 0;
        if (wrong_mode) opna_write(voice.state, 0x100, 0x60);
        opna_write(voice.state, 0x108, 0xe5);
        check(voice.ram[9] == 0xe5, "rejected upload position");
    }
    slots[1] = (Chip){0};
}

void _start(void)
{
    static KernelAPI api = {.kbd_trygetchar=key, .sys_time_now=now, .snd2_dev_count=device_count,
        .snd2_dev_info=device_info, .snd2_caps=caps, .mem_alloc=wave_alloc, .mem_free=wave_release};
    sound_api = kapi = &api;
    check((u32)&resident == SNDL_BASE, "SDK table address");
    resident.header.magic = OS32_SHLIB_MAGIC;
    resident.header.version = SNDL_TABLE_VERSION;
    resident.header._rsvd[0] = OS32_SHLIB_PROTOCOL;
    resident.header.nfunc = SNDL_NFUNC;
    resident.entries[SNDL_E_INIT] = (u32)bind;
    resident.entries[SNDL_E_ADPCM_WRITE] = (u32)sndl_adpcm_write;
    struct player p = {.api=&api, .chip=1};
    voice.mem = (FmvMemory){take, release};
    slots[0] = (Chip){.id=1, .fm=&voice};
    check(!opna_init(voice.state, sizeof voice.state, voice.ram, sizeof voice.ram), "OPNA init");
    for (unsigned i = 0; i < sizeof payload; ++i)
        payload[i] = (i ^ (i >> 8) ^ (i >> 16)) + 1;
    check(!upload_pcm(&p, payload, sizeof payload), "upload failed");
    check(!voice.audio && !voice.pending, "missing upload status");
    check(!memcmp(payload, voice.ram, sizeof payload), "ADPCM RAM differs");
    /* A data-port write after upload must leave RAM untouched. */
    opna_write(voice.state, 0x108, 0);
    check(!memcmp(payload, voice.ram, sizeof payload), "upload mode still active");
    check(!fmv_new(&slots[0].fm, (FmvMemory){wave_alloc, wave_release}, 0, 0, 0), "fresh soft voice");
    p.soft = 1;
    check(!sndl_clock_begin(p.chip, &p.hz), "soft clock begin");
    memset(voice.ram, 0, sizeof voice.ram);
    check(!upload_pcm(&p, payload, sizeof payload), "soft upload failed");
    check(!memcmp(payload, voice.ram, sizeof payload), "soft ADPCM RAM differs");
    memset(voice.ram, 0, sizeof voice.ram);
    cancel_poll = 2;
    check(upload_pcm(&p, payload, sizeof payload) == 1, "upload Esc ignored");
    check(!memcmp(payload, voice.ram, 4096) && !voice.ram[4096], "upload Esc boundary");
    sndl_frame_owner = 0;
    fmv_delete(slots[0].fm);
    memset(&voice, 0, sizeof voice);
    check(!opna_init(voice.state, sizeof voice.state, voice.ram, sizeof voice.ram), "port voice");
    compare_ports();
    direct_upload();
    comparator_ends();
    slots[0] = (Chip){0};
    for (unsigned parts = 0; parts <= (G | K); ++parts) render_notes(&p, parts);
    for (unsigned note = 0; note < 2; ++note) {
        check(memcmp(audio[G|K][note], audio[K][note], 1024), "sampl1 mixed G missing");
        check(memcmp(audio[G|K][note], audio[G][note], 1024), "sampl1 mixed K missing");
        for (unsigned i = 0; i < 1024; i += 2) {
            int sum = (int16_t)le16(audio[G][note]+i) + (int16_t)le16(audio[K][note]+i);
            if (sum > 32767) sum = 32767;
            if (sum < -32768) sum = -32768;
            check(sum == (int16_t)le16(audio[G|K][note]+i), "sampl1 mixed sample differs");
        }
    }
    passed();
}
