#include "v86_pic.h"
#include "v86_mem.h"
struct v86_session_state v86_session;
#define main codec_fixture_main
#include "open.c"
#undef main
#include "sys/hal/sound/snd2_refill_diag.h"

static void interrupt_at(u32 hw)
{
    frame = hw;
    regs[PCM_I_ALTSTAT] = PCM_ALT_PI;
    unsigned flags = irq_save();
    require(pcm_irq(expected_irq, 0) == IRQ_HANDLED, "playback IRQ");
    require(!(regs[PCM_I_ALTSTAT] & PCM_ALT_PI), "playback PI still latched");
    irq_restore(flags);
    require(!(v86_pic_state(1) & 0xff00), "physical PI set guest IRR");
}

/* Interrupt the foreground range check after staging space was reserved. */
static void restart_during_write(const void *buf, u32 bytes)
{
    Snd2Stream *s = &snd2_device(0)->stream;
    u32 epoch = s->epoch;
    tick_count += 100;
    regs[PCM_I_ERRSTAT] = PCM_ERR_DRS;
    interrupt_at(0);
    require(s->stop_pending, "ambiguous position must stop DMA");
    unsigned flags = irq_save();
    pcm_tick();
    require(s->stop_pending && s->epoch == epoch, "DRS pending without PI");
    regs[PCM_I_ERRSTAT] = 0;
    fail_next_setup = 1;
    pcm_tick();
    require(!s->stop_pending && s->restart_pending, "failed restart must retry");
    pcm_tick();
    require(!s->restart_pending && s->epoch == epoch + 1 &&
            (regs[PCM_I_IFACE] & PCM_IFACE_PEN), "tick restart without PI");
    irq_restore(flags);
}

int main(void)
{
    static u8 samples[1024 * PCM_FRAME_BYTES];
    SND2_StreamDesc desc = {.size=sizeof desc, .period_frames=256, .lead_periods=3,
                            .fmt={44100, 16, 2, SND2_ENC_S16LE, 0}};
    u32 id;
    SND2_Caps trace, diag;
    v86_pic_reset();
    v86_session.soft_input = v86_session.active = 1;
    bios = route = 0x20;
    expected_irq = 12;
    expected_route = 0x22;
    pcm_init();
    require(!pcm_hw_register() && !snd2_stream_open(&desc, &id), "open diagnostic stream");
    require(!snd2_caps(SND2_CAPS_PI_TRACE | SND2_PI_ARM, &trace, sizeof trace), "arm PI");
    require(snd2_stream_write(id, samples, sizeof samples) == sizeof samples, "prime stream");
    playing = 1;
    require(!snd2_stream_start(id), "start diagnostic stream");
    unsigned flags = irq_save();
    pcm_tick();
    irq_restore(flags);
    interrupt_at(128);           /* p+1 full */
    interrupt_at(3*256 + 128);   /* p+1 empty and protected */
    interrupt_at(4*256 + 127);   /* below margin */
    interrupt_at(5*256 + 129);   /* first empty period retired */
    require(!snd2_caps(SND2_CAPS_PI_TRACE, &trace, sizeof trace), "read PI");
    require(trace.reserved[0] == 4, "tick included in PI trace");
    require(trace.reserved[5] == 128 && trace.reserved[7] == 127, "phase without refusal");
    require(trace.reserved[6] == (128 | SND2_PI_MARGIN | SND2_PI_SKIP_LATER),
            "margin break outcome");
    require(!snd2_caps(SND2_CAPS_REFILL, &diag, sizeof diag), "read REFILL");
    require(trace.reserved[1] == 768 && trace.reserved[4] == 1 &&
            trace.reserved[1] == diag.reserved[SND2_DIAG_DMA_STEP] &&
            trace.reserved[2] == diag.reserved[SND2_DIAG_EVENT_STG] &&
            trace.reserved[3] == diag.reserved[SND2_DIAG_REFILL_TRIED], "first gap snapshot");
    interrupt_at(5*256 + 130);
    require(!snd2_caps(SND2_CAPS_PI_TRACE, &trace, sizeof trace) && trace.reserved[0] == 4,
            "frozen capture");
    /* req115: PI at phase zero, then two 384-frame DMA advances.
     * A burst published between observations must reach both periods. */
    interrupt_at(6*256);
    require(snd2_stream_write(id, samples, 3*256*PCM_FRAME_BYTES) == 3*256*PCM_FRAME_BYTES,
            "burst accepted");
    unsigned before = snd2_device(0)->stream.underruns;
    frame = 6*256 + 384;
    flags = irq_save();
    pcm_tick();
    irq_restore(flags);
    interrupt_at(9*256);
    require(snd2_device(0)->stream.underruns == before + 1,
            "published burst lost its second period");
    interrupt_at(10*256 + 128);
    require(snd2_stream_write(id, samples, 256*PCM_FRAME_BYTES) == 256*PCM_FRAME_BYTES,
            "late single period accepted");
    interrupt_at(10*256 + 128);
    require(snd2_device(0)->stream.seg_n[11] == 256, "PI left staged period silent");
    Snd2Stream *s = &snd2_device(0)->stream;
    interrupt_at(15*256);
    unsigned played = s->played;
    unsigned written = s->written;
    require(snd2_stream_write(id, samples, sizeof samples) == sizeof samples,
            "wrap burst accepted");
    interrupt_at(2*256);
    require(s->last_hw == 2*256 && s->played == played + 2*256 &&
            s->written == written + 1024, "coalesced PI across ring end");
    written = s->written;
    require(snd2_write_checked(id, samples, 256*PCM_FRAME_BYTES, restart_during_write)
            == 256*PCM_FRAME_BYTES && s->written == written + 256 &&
            s->copied == written, "publish across restart epoch");
    interrupt_at(256);
    require(s->copied == s->written, "new epoch staged data");
    return 0;
}
