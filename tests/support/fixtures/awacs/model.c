/* PPC_SOUND_DESIGN §4, §5, §9-1. LE host, BE samples in the ring. */
#include "io.h"
#include "snd2.h"
#include "kstring.h"
#include "sys/dev/sound/awacs/awacs.h"
#include "tests/support/fixtures/fm_control/check.h"
#define require check

static u32 reg[17], dma[5], table[17][4];
static u8 ring[16384] __attribute__((aligned(4)));
static struct awacs_context ctx = {
    .reg = (u8 *)reg, .odma = (u8 *)dma, .cmd = (u8 *)table,
    .ring = ring, .cmd_pa = 0x10000
};
static void (*poll)(void);
static u32 now, starts, stops, slot, flushing, count, codec[32], consumed, running;
static u32 stopped_at;
static short input[2 * 8192];
static Snd2Stream *stream;
unsigned model_if = 1;

/* Frees are ignored: the pool holds every open of this run. */
void *kmalloc(u32 n)
{
    static u8 pool[1 << 20] __attribute__((aligned(16)));
    static u32 used;
    void *p = pool + used;
    used += (n + 15) & ~15u;
    require(used <= sizeof(pool), "model pool");
    return p;
}
void kfree(void *p) { (void)p; }
int res_owner_get(void) { return 1; }
u32 tick_clock_ms(void) { return now; }
void tick_pcm_set(void (*fn)(void)) { poll = fn; }

u32 mmio_rd32_le(const volatile void *p)
{
    if (p == &dma[1]) {
        if (flushing) return --flushing ? 0x2400 : 0;
        return running ? 0x8400 : 0;
    }
    return *(const volatile u32 *)p;
}

void mmio_wr32_le(volatile void *p, u32 v)
{
    if (p == &reg[4]) {
        require(count < 32, "codec overflow");
        codec[count++] = v;
    } else if (p == dma) {
        if (v == 0xFC000000) {
            starts = stops = count = consumed = running = 0;
        } else if (v == 0xD8008000) {
            require(!flushing && dma[4] == 0xff000000 && !dma[2] &&
                    dma[3] == 0x10000, "RUN setup");
            for (int i = 0; i < 17; i++)
                require(!table[i][3], "stale status");
            slot = 0;
            starts++;
            running = 1;
        } else {
            require(v == 0xA0002000, "stop");
            /* A repeated stop raises FLUSH again. */
            flushing = 2;
            running = 0;
            stopped_at = consumed;
            stops++;
        }
    } else {
        require(!flushing, "table while active");
    }
    *(volatile u32 *)p = v;
}

static void observe(void)
{
    unsigned flags = irq_save();
    require(poll != NULL, "poll");
    poll();
    irq_restore(flags);
}

/* Fetch a block, then post the completion before the next timer visit. */
static void step(int visit)
{
    if (slot == 16) {
        require(table[16][0] == 0x600c0000, "NOP");
        require(table[16][2] >= dma[3] && !(table[16][2] % 16), "branch alignment");
        slot = (table[16][2] - dma[3]) / 16;
    }
    require(slot < 16, "branch");
    u32 *cmd = table[slot++];
    require(cmd[0] == 0x00300400 && !cmd[2] &&
            cmd[1] == 0x11000 + (slot - 1) * 1024, "OUT_MORE");
    u8 *data = ring + (cmd[1] - 0x11000);
    if (visit) {
        for (int i = 0; i < 1024; i += 4) {
            if (!(data[i] | data[i+1] | data[i+2] | data[i+3])) continue;
            require(consumed < 8192, "extra sample");
            for (int j = 0; j < 4; j++)
                require(data[i+j] == ((u8 *)input)[4*consumed + (j^1)], "BE samples");
            consumed++;
        }
    }
    cmd[3] = 0x84000000;
    now += 12;
    if (visit) {
        observe();
        require(!cmd[3], "position status");
    }
}

i32 exec_sys_yield(void) { step(1); return 0; }

static u32 open_stream(u32 lead, u32 rate, int phones)
{
    SND2_StreamDesc d = {.size = sizeof d, .fmt = {rate,16,2,SND2_ENC_S16LE,0},
                         .period_frames = 256, .lead_periods = lead};
    u32 id, out = phones ? 0x1c80 : 0x1e00;
    reg[8] = phones ? 4 : 0;
    reg[16] = 1;
    require(!snd2_stream_open(&d, &id), "open");
    require(reg[0] == (rate == 22050 ? 0x211 : 0x11) && !reg[16], "rate");
    u32 expected[] = {0x2bb, out, 0x6000, 0x53cf, out, 0x7000, 0x2000, 0x4000};
    require(count == 8, "codec count");
    for (int i = 0; i < 8; i++) require(codec[i] == expected[i], "output select");
    return id;
}

static void abort_stream(u32 id)
{
    require(!snd2_stream_close(id, SND2_CLOSE_ABORT) && !poll, "abort poll");
    require(!flushing && stops, "release");
}

static void play(u32 id, u32 frames)
{
    require(snd2_stream_write(id, input, frames*4) == frames*4 &&
            !snd2_stream_start(id), "start");
}

static void check_fill(void)
{
    u8 b[32] __attribute__((aligned(4)));
    for (int off = 0; off < 4; off++)
        for (int n = 0; n <= 20; n++) {
            for (int i = 0; i < 32; i++) b[i] = 42;
            require(kmemset(b+off, 0x1ab, n) == b+off, "fill return");
            for (int i = 0; i < 32; i++)
                require(b[i] == (i >= off && i < off+n ? 0xab : 42), "fill bounds");
        }
}

void _start(void)
{
    check_fill();
    SND2_DevInfo info = {.kind = SND2_KIND_PCM_OUT, .driver = "awacs"};
    require(!snd2_register(&awacs_backend, &ctx, &info), "register");
    stream = &snd2_device(0)->stream;
    for (int i = 0; i < 8192; i++) {
        input[2*i] = i+1;
        input[2*i+1] = -257-i;
    }
    for (int lead = 1; lead <= 7; lead += 6) {
        u32 id = open_stream(lead, 22050, 0);
        play(id, stream->cap);
        for (int i = 1; i <= 22; i++) {
            step(1);
            require(consumed == i*256 && !stream->underruns && !stream->epoch, "continuous");
            require(snd2_stream_write(id, input + stream->written*2, 1024) == 1024, "refill");
        }
        abort_stream(id);
        require(stops == 1 && consumed == 22*256, "immediate stop");
    }

    u32 id = open_stream(1, 22050, 0);
    require(snd2_stream_write(id, input, 68) == 68 &&
            !snd2_stream_close(id, SND2_CLOSE_DRAIN) && consumed == 17 &&
            stopped_at == 17 && slot == 1 && stops == 1 && !poll && !flushing, "short drain");

    id = open_stream(1, 44100, 1);
    reg[8] = 0;
    require(!snd2_stream_volume(id, 0, 0) && !snd2_stream_volume(id, 0, 0) &&
            !snd2_stream_volume(id, 50, 100), "volume");
    u32 volume[] = {0x1e80,0x23cf,0x43cf,0x23cf,0x43cf,0x1c80,0x21c0,0x41c0};
    require(count == 16, "mute count");
    for (int i = 0; i < 8; i++) require(codec[8+i] == volume[i], "mute sequence");
    abort_stream(id);
    require(!starts && stops == 1, "idle close");

    id = open_stream(7, 22050, 0);
    play(id, stream->cap);
    step(1);
    require(!snd2_stream_pause(id), "pause");
    for (int i = 0; i < 5; i++) step(1);
    u32 before = stream->played;
    require(before == consumed && before >= 256 && before < 6*256 &&
            !snd2_stream_start(id), "resume");
    for (int i = 0; i < 5; i++) step(1);
    require(stream->played == consumed && consumed > before && !stream->epoch, "continuity");
    abort_stream(id);

    id = open_stream(1, 22050, 0);
    play(id, stream->cap);
    for (int i = 0; i < 16; i++) step(0);
    observe();
    require(stream->stop_pending && flushing && starts == 1, "stop pending");
    table[0][0] = 0;
    observe();
    require(starts == 2, "restart blocked by a repeated stop");
    require(stops == 1 && stream->epoch == 1 &&
            !stream->stop_pending && table[0][0] == 0x00300400, "restart");
    abort_stream(id);
    passed();
}
