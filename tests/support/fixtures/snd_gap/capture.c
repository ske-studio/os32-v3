#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
/* glibc stat shorthands collide with the SDK file-stat field names. */
#undef st_atime
#undef st_mtime
#undef st_ctime

#include "arch_tick_budget.h"
#include "kstring.h"
#include "memmap.h"
#include "pgalloc.h"
#include "snd2_int.h"

#define main export_capture
#include "userland/diag/snd_gap/main.c"
#undef main

static u8 backing[2 * 1024 * 1024];
static u8 ring[SND2_MAX_RING_FRAMES * SND_GAP_FRAME_BYTES];
static u8 pcm[SND_GAP_PERIOD_BYTES];
static unsigned allocations;

static void require(int ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "%s\n", message);
        exit(1);
    }
}

u32 pgalloc_alloc_phys(u32 owner, int n)
{
    require(owner == LEDGER_OWNER_KERNEL &&
            n * MEM_PAGE_SIZE <= sizeof(backing), "capture storage allocation");
    ++allocations;
    return V2P(backing);
}

void *kmemcpy(void *dst, const void *src, u32 n) { return memcpy(dst, src, n); }
void *kmemset(void *dst, int value, u32 n) { return memset(dst, value, n); }
u32 arch_tick_budget_base(void) { return 200; }
u32 arch_tick_budget_elapsed(u32 base)
{
    require(base == 200, "copy timing base");
    return 11;
}

u32 snd2_frame_bytes(const Snd2Stream *s)
{
    return s->fmt.bits / 8 * s->fmt.channels;
}

/* snd2_seg.c の append が内部の render の後に呼ぶ (B2)。この試験は render を付けないので呼ばれない。 */
void snd2_stg_publish(Snd2Stream *s, u32 frames) { s->written += frames; }

void snd2_stg_read(const Snd2Stream *s, u32 first, void *dst, u32 frames)
{
    (void)s;
    for (u32 frame = 0; frame < frames; ++frame)
        memcpy((u8 *)dst + frame * SND_GAP_FRAME_BYTES,
               pcm + ((first + frame) % SND_GAP_PERIOD) * SND_GAP_FRAME_BYTES,
               SND_GAP_FRAME_BYTES);
}

static int open_output(const char *path, int flags)
{
    require(flags == (KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC), "export open flags");
    return open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
}
static void close_output(int fd) { require(close(fd) == 0, "export close"); }
static int write_short(int fd, const void *data, u32 size)
{
    return write(fd, data, size > 71 ? 71 : size);
}

static struct snd_gap_info capture_info(void)
{
    struct snd_gap_info info;
    require(!snd_gap_call(SND_GAP_INFO, &info, sizeof(info)), "capture info");
    return info;
}

int main(int argc, char **argv)
{
    require(argc == 2, "capture fixture needs an output directory");
    KernelAPI api = {.sys_open = open_output, .sys_close = close_output,
                     .sys_write = write_short, .kdebug_call = snd_gap_call};
    char *arm[] = {"snd_gap", "arm"};
    char *read[] = {"snd_gap", "read", argv[1]};
    struct snd_gap_info info;
    Snd2Stream s = {.fmt = {22050, 16, 2, SND2_ENC_S16LE, 0},
                    .period = SND_GAP_PERIOD, .lead = 7, .margin = 128,
                    .nseg = SND2_MAX_SEGMENTS, .ring = ring};
    Snd2Stream other = s;
    for (u32 i = 0; i < sizeof(pcm); ++i) pcm[i] = (u8)i;
    require(snd_gap_call(SND_GAP_INFO, &info, sizeof(info)) == OS32_ERR_BUSY,
            "capture before DRAIN");
    require(export_capture(2, arm, &api) == 0, "exporter arm");
    snd_gap_bind(17, &s);
    snd_gap_bind(18, &other);
    require(snd_gap_call(SND_GAP_ARM, 0, 0) == OS32_ERR_BUSY, "arm during capture");
    snd_gap_submit(18, pcm, sizeof(pcm));
    snd_gap_submit(17, pcm, 20);
    snd_gap_submit(17, pcm + 20, sizeof(pcm) - 20);
    snd_gap_submit(17, pcm, sizeof(pcm));
    snd_gap_retire(&other, 0, pcm, 0, 10, 1);

    snd2_seg_reset(&s, 10);
    s.written = SND_GAP_PERIOD;
    snd2_seg_prime(&s);
    s.written += SND_GAP_PERIOD;
    require(!snd2_seg_observe(&s, 1, 128, 15, 0) && !s.seg_n[1], "tick preserves margin");
    require(!snd2_seg_observe(&s, 1, 128, 16, 1) && s.seg_n[1] == SND_GAP_PERIOD,
            "PI fills next period inside margin");
    require(!snd2_seg_observe(&s, 1, 3 * SND_GAP_PERIOD, 45, 1), "retire two data periods and tail");
    snd_gap_snapshot(&s);
    snd_gap_finish(17, 1, 0);
    info = capture_info();
    require(info.drain == 1 && info.rc == 0 && info.played == 512 && info.written == 512 &&
            info.periods == 3 && info.data_periods == 2 && !info.lost, "DRAIN snapshot");
    struct snd_gap_read bounds = {.kind = SND_GAP_PERIODS,
                                  .offset = info.periods * sizeof(struct snd_gap_period), .count = 1};
    require(snd_gap_call(SND_GAP_READ, &bounds, sizeof(bounds)) == OS32_ERR_INVAL,
            "period capture read bounds");
    require(export_capture(3, read, &api) == 0, "exporter read");

    require(export_capture(2, arm, &api) == 0 && allocations == 1, "rearm reuses storage");
    require(snd_gap_call(SND_GAP_INFO, &info, sizeof(info)) == OS32_ERR_BUSY, "rearm invalidates old info");
    snd_gap_bind(33, &s);
    for (unsigned i = 0; i < 641; ++i) snd_gap_retire(&s, 1, ring, 0, 10, 1);
    snd_gap_lost(&s);
    snd_gap_submit(33, pcm, sizeof(backing));
    snd_gap_snapshot(&s);
    snd_gap_finish(33, 0, OS32_ERR_IO);
    info = capture_info();
    require(info.periods == 640 && info.lost == 3 && !info.submitted_bytes &&
            !info.drain && info.rc == OS32_ERR_IO, "retire capacity and capture loss");
    puts("PASS capture arm, refill, DRAIN, export and capacity");
}
