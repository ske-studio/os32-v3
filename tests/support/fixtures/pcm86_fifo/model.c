/* Expectations from docs/design/drivers/sound/pcm86.md, NP21/W rev108. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "io.h"
#include "snd2.h"
#include "opn_chip.h"
#include "fm_module.h"
#include "sys/dev/sound/pcm86/pcm86.h"
#include "sys/dev/sound/soft_opna/soft_opna.c"
#include "pcm_contract.h"

unsigned model_if = 1;
static int (*service)(int);
static unsigned control, pending, bytes, level, threshold, dac, polls, acks, code;
static u8 output[32768];
static short input[2 * 5120];
static int busy;
static u32 now;

static void require(int ok, const char *why)
{
    if (!ok) { fprintf(stderr, "%s\n", why); exit(1); }
}

void *kmalloc(u32 n) { return malloc(n); }
void kfree(void *p) { free(p); }
int kstrcmp(const char *a, const char *b) { return strcmp(a, b); }
void *kmemset(void *p, int v, u32 n) { return memset(p, v, n); }
void *kmemcpy(void *p, const void *s, u32 n) { return memcpy(p, s, n); }
static int model_owner = 1;
int res_owner_get(void) { return model_owner; }
u32 tick_clock_ms(void) { return now; }
u32 pgalloc_alloc_phys(u32 who, int n)
{
    static u8 ring[16384], state[STATE_PAGES * PAGE_SIZE], ram[OPNA_ADPCM_BYTES];
    return V2P(n == 4 ? ring : n == STATE_PAGES ? state : ram);
}
int pgalloc_free_n_owner(u32 who, u32 pfn, int n) { return 0; }
int vfs_open(const char *path, int mode) { return -1; }
void vfs_close(int fd) {}
int opna_kernel_init(void *state, unsigned n, u8 *ram, unsigned size, unsigned *irq) { return 0; }
static struct machcfg cfg = {.snd_flags = SND2_DEV_SOFT_CPU};
const struct machcfg *machcfg_get(void) { return &cfg; }

int fm_pcm86_open(int (*fn)(int))
{
    if (busy) return OS32_ERR_BUSY;
    service = fn;
    bytes = dac = polls = acks = 0;
    return 0;
}
void fm_pcm86_ready(void) { require(!model_if && acks == 1, "start ack"); }
void fm_pcm86_close(void)
{
    require(!(control & 0x80) && !level, "release");
    service = NULL;
}

static unsigned fm_reg, fm_value;
unsigned inp(unsigned port)
{
    if (port == 0x188) return 0;
    if (port == 0xa468) return (control & ~16U) | pending;
    if (port == 0xa46a) return 0x80;
    require(port == 0xa466 && model_if && control == (0x80 | code), "wait context");
    if (++polls == 1) {
        /* The last push scheduled pcm86_cb while run was still set. */
        require(level > threshold, "tail above threshold");
        level = threshold;
        unsigned flags = irq_save(), before = bytes;
        require(service(1) == 1 && bytes == before && control == (0x80 | code),
                "tail FIFO IRQ");
        irq_restore(flags);
        return 0;
    }
    level = 0;
    return 0x40;
}

void outp(unsigned port, unsigned value)
{
    if (port == 0x188 || port == 0x18a) return;
    if (port == 0x18c) { fm_reg = value; return; }
    if (port == 0x18e) { fm_value = value; return; }
    if (port == 0xa466) require(value == 0xa0 && !dac++, "DAC");
    else if (port == 0xa46a) {
        if (control & 32) threshold = (value + 1) * 128;
        else require(value == 0xb2, "format");
    } else if (port == 0xa46c) {
        require(dac && threshold != 0 && bytes < sizeof output, "FIFO setup");
        output[bytes++] = value;
        ++level;
    } else {
        require(port == 0xa468 && (value & 7) == code, "rate");
        if ((control & 128) && !(value & 128)) require(polls >= 2, "empty wait");
        if (value & 8) level = pending = 0;
        if ((value & 32) && !level) pending = 16;
        if ((control & 0xf0) == 0xa0 && (value & 0xf0) == 0xb0) {
            require(level > threshold && bytes == (acks + 2) * 1024, "refill before ack");
            ++acks;
            pending = 0;
        }
        control = value;
    }
}

static void consume_to(unsigned remaining)
{
    require(model_if && level > threshold, "drain progress");
    unsigned flags = irq_save();
    level = remaining;
    now += code ? 12 : 6;
    if (code && acks == 1) {
        unsigned before = bytes;
        require(!pending && !service(0) && bytes == before && acks == 1, "timer only");
        require(service(1) == 1 && bytes == before + 1024 && acks == 2, "hidden FIFO request");
    } else {
        pending = 16;
        require(service(0) == 1, "IRQ");
    }
    require(!pending && !service(0), "duplicate refill");
    irq_restore(flags);
}

i32 exec_sys_yield(void)
{
    consume_to(threshold - 4);
    return 0;
}

static void verify(unsigned frames, int left, int right)
{
    require(bytes >= frames * 4, "short output");
    for (unsigned i = 0; i < bytes / 2; ++i) {
        int q = i & 1 ? right : left;
        u16 x = i < frames * 2 ? (input[i] * q / 100) : 0;
        if (i < frames * 2 && input[i] < 0 && q == 50 && (input[i] & 1)) --x;
        require(output[i*2] == x >> 8 && output[i*2+1] == (x & 255), "sample order");
    }
}

static unsigned rendered, wave;
static int take(void) { return 0; }
static void drop(void) {}
unsigned opna_b_size(void) { return STATE_PAGES * PAGE_SIZE; }
void opna_b_init(void *p, u8 *ram) {}
void opna_b_reset(void *p) { rendered = wave = 0; }
u8 opna_b_status(void *p, u8 t) { return t; }
u8 opna_b_read(void *p, unsigned r) { return 0; }
void opna_b_write(void *p, unsigned r, u8 v)
{
    require(r >= 0x100 && r <= 0x110, "FM register stolen");
    /* Model two waves at distinct start addresses. */
    if (r == 0x102) wave = v;
    if (r == 0x100 && (v & 0x80)) rendered = wave ? 2048 : 0;
}
void opna_b_render(void *p, short *lr, unsigned frames)
{
    require(frames == 256 && rendered < 5120, "render period");
    memcpy(lr, input + 2 * rendered, frames * 4);
    rendered += frames;
}

static void check_adpcm(struct pcm86_context *adapter, SND2_StreamDesc *d)
{
    struct fm_shared shared = {.take = take, .drop = drop};
    struct opn_chip chip = {.model = OPN_PROBE_OPNA, .shared = &shared, .is86 = 1};
    SND2_DevInfo info = {.kind = SND2_KIND_FM};
    SND2_ChipCaps caps;
    require(!snd2_unregister(0), "remove model output");
    int dev = snd2_chip_register(&opn_chip_backend, &chip, &info);
    require(dev >= 0 && !snd2_chip_caps(dev, &caps, sizeof caps) &&
            !caps.adpcm_bytes && !(caps.flags & SND2_CHF_ADPCM), "no output");
    /* Reuse the FIFO as the modeled CS sink. Only its registration differs. */
    SND2_DevInfo cs = {.kind = SND2_KIND_PCM_OUT, .driver = "cs4231"};
    SND2_DevInfo fifo = {.kind = SND2_KIND_PCM_OUT, .driver = "pcm86"};
    require(!snd2_register(&pcm86_backend, adapter, &cs), "CS register");
    snd2_refresh_fm_caps();
    require(!snd2_chip_caps(dev, &caps, sizeof caps) && caps.adpcm_bytes == 262144 &&
            (caps.flags & SND2_CHF_ADPCM), "stale FM caps");
    u32 h, id;
    SND2_RegW stop[] = {{1,11,0}, {1,1,0}, {1,0,0x21}, {1,0x30,0x55}};
    SND2_RegW start = {1,0,0xa0};
    require(!snd2_chip_open(dev, &h) && snd2_chip_write(h, stop, 4) == 4 &&
            fm_reg == 0x30 && fm_value == 0x55 && !snd2_stream_open(d, &id), "FM only");
    require(snd2_chip_write(h, &start, 1) == OS32_ERR_BUSY &&
            !snd2_stream_close(id, SND2_CLOSE_ABORT) && snd2_chip_write(h, &start, 1) == 1 &&
            snd2_device(0)->stream.owner && !snd2_chip_close(h) && !service, "CS fallback");
    struct pcm86_context second = {.dev = 1};
    require(snd2_register(&pcm86_backend, &second, &fifo) == 1, "second PCM");
    require(!snd2_chip_open(dev, &h) && snd2_chip_write(h, &start, 1) == 1 &&
            snd2_device(1)->stream.owner && !snd2_device(0)->stream.owner, "86 first");
    exec_sys_yield();
    verify(768, 100, 100);
    u32 stream = chip.stream;
    unsigned boundary = rendered;  /* Includes periods already mixed ahead of the FIFO. */
    SND2_RegW next[] = {{1,2,1}, start};
    require(snd2_chip_write(h, next, 2) == 2 && chip.streaming && chip.stream == stream &&
            service && !polls && bytes == 768 * 4, "START keeps stream");
    while (bytes < (boundary + 256) * 4) exec_sys_yield();
    require(bytes == (boundary + 256) * 4, "next period");
    for (unsigned i = 0; i < (boundary + 256) * 2; ++i) {
        unsigned sample = i < boundary * 2 ? i : 2048 * 2 + i - boundary * 2;
        u16 x = input[sample];
        require(output[2*i] == x >> 8 && output[2*i+1] == (x & 255), "START waveform");
    }
    require(snd2_chip_write(h, stop, 3) == 3 && service, "STOP keeps stream");
    model_owner = 2;
    snd2_chip_reclaim(1);
    require(!service && !snd2_pcm_busy() && !chip.state, "ADPCM reclaim");
    chip.adpcm_256k = 1;
    require(!opn_chip_backend.caps(&chip, &caps) && caps.adpcm_bytes && !chip.supplement,
            "real RAM first");
    chip.is86 = chip.adpcm_256k = 0;
    require(!opn_chip_backend.caps(&chip, &caps) && !caps.adpcm_bytes, "73 excluded");
}

int main(void)
{
    struct pcm86_context adapter = {0};
    SND2_DevInfo info = {.kind = SND2_KIND_PCM_OUT, .driver = "pcm86"};
    require(!snd2_register(&pcm86_backend, &adapter, &info), "register");
    Snd2Stream *s = &snd2_device(0)->stream;
    for (int i = 0; i < 5120; ++i) {
        input[2*i] = i + 1;
        input[2*i+1] = -i - 257;
    }
    SND2_StreamDesc d = {.size = sizeof d, .fmt = {44100,16,2,SND2_ENC_S16LE,0},
                         .period_frames = 256, .lead_periods = 1};
    u32 id;
    busy = 1;
    require(snd2_stream_open(&d, &id) == OS32_ERR_BUSY, "rollback");
    busy = 0;
    require(!snd2_stream_open(&d, &id) && snd2_stream_write(id, input, 2048) == 2048 &&
            !snd2_stream_start(id), "prime");
    for (unsigned i = 2; i < 19; ++i) {
        require(s->last_hw == (i-1)*256 % 4096 && !s->underruns, "position");
        require(snd2_stream_write(id, input + i*512, 1024) == 1024, "publish");
        if (i == 2) consume_to(0);  /* First IRQ delayed until empty. */
        else exec_sys_yield();
    }
    require(!s->underruns && snd2_stream_write(id, input + 19*512, 4) == 4 &&
            !snd2_stream_close(id, SND2_CLOSE_DRAIN), "tail drain");
    verify(19*256+1, 100, 100);
    require(!snd2_stream_open(&d, &id) && snd2_stream_write(id, input, 4) == 4 &&
            !snd2_stream_close(id, SND2_CLOSE_DRAIN), "idle drain");
    require(!s->underruns, "idle drain underrun");
    require(bytes == 2048 && polls >= 2 && !(control & 128), "idle drain empty wait");
    verify(1, 100, 100);
    code = 2;
    d.fmt.rate = 22050;
    for (unsigned l = 0; l <= 100; l += 50) {
        require(!snd2_stream_open(&d, &id) && !snd2_stream_volume(id, l, 100-l) &&
                snd2_stream_volume(id, 101, 0) == OS32_ERR_INVAL &&
                snd2_stream_volume(id, 0, 101) == OS32_ERR_INVAL, "volume");
        require(snd2_stream_write(id, input, 1024) == 1024 && !snd2_stream_start(id), "start");
        exec_sys_yield();
        require(s->underruns == 1 && !snd2_stream_close(id, SND2_CLOSE_ABORT), "underrun");
        verify(256, l, 100-l);
    }
    require(!pcm_open(22050) && !pcm_set_volume(50) && pcm_write(input, 4) == 4 &&
            !pcm_close(), "v1");
    verify(1, 50, 50);
    struct soft_opna fm = {0};
    require(!soft_opna_open(&fm) && s->lead == 7 && s->period == 256 &&
            snd2_stream_write(fm.stream, input, 2048) == 2048 &&
            !snd2_stream_start(fm.stream), "soft");
    soft_opna_release(&fm);
    verify(512, 100, 100);
    require(!service, "cleanup");
    check_adpcm(&adapter, &d);
    return 0;
}
