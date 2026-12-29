/* Reference emission/read: nouveau nv10_fence.c:33-41,53-55;
 * nv17_fence.c:90-93 selects these operations. Absolute deadlines, epochs
 * and INIT/DRAIN routing follow GF_FEAT2_DESIGN sections 6 and the addendum.
 * Sequence distance and deadline horizon are each below 2^31 by contract. */
#include "accel.h"
#include "wait_diag.h"

/* GFX3D_DESIGN §6 Ge, accel_m2mf.c M2MF_NOP. */
#define M2MF_NOTIFY 0x0104U
#define M2MF_WRITE_INTERRUPT 1U
#define M2MF_NOP 0x0100U
#define GF2_FENCE_BAR 0U
#define GF2_FENCE_WIDTH 4U
#define GF2_FENCE_REFERENCE \
    (GF2_USER_BASE + GF2_CHID * GF2_USER_STRIDE + GF2_USER_REFERENCE)

static int fence_state(struct gf2_chan *ch)
{
    int rc = gf2_fault_check(ch);
    if (rc) return rc;
    if (ch->state != GF2_INIT && ch->state != GF2_RUN &&
        ch->state != GF2_DRAIN) return GF2_ESTATE;
    return GF2_OK;
}

int gf2_fence_emit(struct gf2_chan *ch, struct gf2_fence *out, u32 deadline_us)
{
    int rc = fence_state(ch);
    u32 seq;

    if (rc) return rc;
    seq = ++ch->seq;
    if (ch->state == GF2_RUN)
        rc = gf2_emit(ch, GF2_REFERENCE_SUBCHANNEL, GF2_REFERENCE_METHOD,
                       false, &seq, 1, deadline_us);
    else
        rc = gf2_push_reference(ch, seq, deadline_us);
    if (rc) return rc;
    rc = gf2_kick(ch);
    if (rc) return rc;
    *out = (struct gf2_fence){ch->epoch, seq};
    return GF2_OK;
}

static int fence_done(struct gf2_chan *ch, u32 seq, u32 observed, int *done)
{
    *done = (i32)(observed - seq) >= 0;
    if (!*done || !ch->mpeg_seq || (i32)(seq - ch->mpeg_seq) < 0) return GF2_OK;

    /* Before REFERENCE, an idle engine could still be waiting to start. */
    u32 status;
    if (ch->f->io.read(ch->f->io.opaque, GF2_FENCE_BAR, GF2_MPEG_STATUS,
                       GF2_FENCE_WIDTH, &status)) return GF2_EIO;
    *done = !(status & 1);
    if (*done) ch->mpeg_seq = 0;
    return GF2_OK;
}

int gf2_fence_wait(struct gf2_chan *ch, struct gf2_fence fence, u32 deadline_us)
{
    struct gf_io *io = &ch->f->io;

    bool notify = ch->f->notify_wait;
    if (notify) {
        const u32 interrupt = M2MF_WRITE_INTERRUPT, zero = 0;
        int rc = gf2_emit(ch, GF3_SUBC_M2MF, M2MF_NOTIFY, false, &interrupt, 1, deadline_us);
        if (!rc) rc = gf2_emit(ch, GF3_SUBC_M2MF, M2MF_NOP, false, &zero, 1, deadline_us);
        if (!rc) rc = gf2_kick(ch);
        if (rc) return rc;
    }
    for (;;) {
        u32 now, observed, delay;
        int rc = fence_state(ch);
        if (rc) return rc;
        if (fence.epoch != ch->epoch) return GF2_EFAULT;
        if (io->timing.clock_us(io->opaque, &now)) return GF2_EIO;
        if ((i32)(now - deadline_us) >= 0) {
            if (gf_wait_timeout(io, "fence_reference", GF2_FENCE_REFERENCE,
                                "signed(reference-seq)>=0", " reference=", deadline_us, now)) {
                serial_puts_polled(" seq="); serial_diag_u32(fence.seq);
                serial_puts_polled("\r\n");
            }
            return GF2_ETIME;
        }
        if (io->read(io->opaque, GF2_FENCE_BAR, GF2_FENCE_REFERENCE,
                     GF2_FENCE_WIDTH, &observed)) return GF2_EIO;
        int done;
        rc = fence_done(ch, fence.seq, observed, &done);
        if (rc || done) return rc;
        delay = deadline_us - now;
        if (delay > GF2_WAIT_MAX_US) delay = GF2_WAIT_MAX_US;
        if (notify) {
            /* Like gf_production_wait, but interruptible. No timer tick
             * is short enough to bound a halt by GF2_WAIT_MAX_US. */
            u32 start = now;
            while (ch->f->notify_wait && now - start < delay)
                if (io->timing.clock_us(io->opaque, &now)) return GF2_EIO;
            notify = ch->f->notify_wait;
        } else if (io->timing.wait_us(io->opaque, delay)) return GF2_EIO;
    }
}

int gf2_fence_poll(struct gf2_chan *ch, struct gf2_fence fence, int *done)
{
    u32 observed;
    int rc = fence_state(ch);
    if (rc) return rc;
    if (fence.epoch != ch->epoch) return GF2_EFAULT;
    if (ch->f->io.read(ch->f->io.opaque, GF2_FENCE_BAR, GF2_FENCE_REFERENCE,
                       GF2_FENCE_WIDTH, &observed)) return GF2_EIO;
    return fence_done(ch, fence.seq, observed, done);
}
