#include "soft_opna_contract.h"
#include "check.h"

static u8 pcm[FM_FRAMES * 4];
static struct soft_opna fm;
static u32 capacity, samples, accepted, limit, edge_at, starts, closes;
static int stop_on_room, stop_on_render, stop_on_yield;

int soft_opna_render(struct soft_opna *f, u8 *dst, u32 room, u32 *used, u32 *frames)
{
    check(dst == pcm + 4 * (samples % FM_FRAMES), "PCM append position");
    if (edge_at > samples && room > edge_at - samples) room = edge_at - samples;
    for (unsigned i = 0; i < room * 4; ++i) dst[i] = (samples + i / 4) % 251 + 1;
    samples += room;
    *frames = *used = room;
    if (stop_on_render) f->stop = 1;
    return samples == edge_at;
}

int snd2_stream_pos(u32 stream, SND2_Pos *out)
{
    if (stop_on_room) fm.stop = 1;
    *out = (SND2_Pos){.cap = capacity, .written = accepted, .played = accepted, .state = SND2_ST_RUN};
    return 0;
}

int snd2_stream_write(u32 stream, const void *buffer, u32 bytes)
{
    check(buffer == pcm + 4 * (accepted % FM_FRAMES), "retained suffix");
    unsigned count = bytes / 4;
    if (count > limit) count = limit;
    for (unsigned i = 0; i < count * 4; ++i) {
        unsigned n = accepted + i / 4;
        check(((const u8 *)buffer)[i] == (n < samples ? n % 251 + 1 : 0), "tail bytes");
    }
    accepted += count;
    return count * 4;
}

int snd2_stream_start(u32 stream) { ++starts; return 0; }
int snd2_stream_close_interruptible(u32 id, u32 how, const volatile int *stop, int *owned)
{
    check(how == (*stop ? SND2_CLOSE_ABORT : SND2_CLOSE_DRAIN), "close mode");
    ++closes;
    *owned = 0;
    return 0;
}
void *kmemset(void *dst, int val, u32 n)
{
    for (unsigned i = 0; i < n; ++i) ((u8 *)dst)[i] = val;
    return dst;
}
int exec_sys_yield(void) { check(stop_on_yield, "unexpected yield"); fm.stop = 1; return 0; }
u32 tick_clock_ms(void) { return 0; }

void _start(void)
{
    fm = (struct soft_opna){.pcm = pcm, .opened = 1};
    edge_at = 256;
    for (capacity = 0; capacity < FM_FRAMES; ++capacity)
        check(!soft_opna_supply(&fm) && samples == capacity && !accepted, "short room");
    check(soft_opna_supply(&fm) && samples == 256 && !accepted, "edge before submit");
    capacity = 0;
    check(!soft_opna_supply(&fm) && !starts && !accepted, "full sink");
    limit = 37;
    check(!soft_opna_supply(&fm) && starts == 1 && accepted == 37, "positive start");
    limit = 256;
    check(!soft_opna_supply(&fm) && starts == 1 && accepted == 256, "suffix submit");
    capacity = 13;
    check(!soft_opna_supply(&fm) && samples == 269, "tail supply");
    check(!soft_opna_finish(&fm, 1) && accepted == 512 && !fm.opened && closes == 1, "tail drain");
    fm = (struct soft_opna){.pcm = pcm, .opened = 1};
    samples = accepted = limit = 0;
    stop_on_yield = 1;
    check(!soft_opna_supply(&fm) && !soft_opna_finish(&fm, 1) && fm.stop && !accepted, "STOP at full tail");
    fm = (struct soft_opna){.pcm = pcm, .opened = 1};
    samples = 0;
    capacity = 512;
    edge_at = 0;
    limit = FM_FRAMES;
    stop_on_room = 1;
    check(!soft_opna_supply(&fm) && fm.stop && !samples && !accepted, "STOP before render");
    stop_on_room = fm.stop = 0;
    stop_on_render = 1;
    check(soft_opna_supply(&fm) >= 0 && fm.stop && !accepted &&
          !soft_opna_finish(&fm, 0) && closes == 3, "STOP during render");
    passed();
}
