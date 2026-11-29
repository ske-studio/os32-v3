#ifndef SND2_REFILL_DIAG_H
#define SND2_REFILL_DIAG_H

/* Query snd2_caps(dev | SND2_CAPS_REFILL, ...) for a running stream.
 * The diagnostic snapshot occupies reserved[] only on this query. */
#define SND2_CAPS_OBSERVATION_GAP 0x40000000UL
/* Diagnostic caps request. Bits 8..16 select the first physical ring slot.
 * ARM starts a new capture. The first read freezes the capture. */
#define SND2_CAPS_PI_TRACE 0x20000000UL
#define SND2_PI_ARM        0x00100000UL
#define SND2_PI_RING       512U
#define SND2_PI_BATCH      8U
#define SND2_PI_PHASE_MASK 0xffffU
#define SND2_PI_NO_POS     0xffffU
#define SND2_PI_MARGIN     (1U << 16)
#define SND2_PI_SKIP_LATER (1U << 17)
#ifdef SND2_REFILL_DIAG
void snd2_pi_margin_break(unsigned int lead);
#endif
#define SND2_ADVANCE_PI    0x80000000UL
#define SND2_CAPS_REFILL 0x80000000UL
enum {
    SND2_DIAG_PI, SND2_DIAG_TICK, SND2_DIAG_MAX_US,
    SND2_DIAG_MIN_STG, SND2_DIAG_FRAME, SND2_DIAG_SEG_N,
    SND2_DIAG_NEXT_FIRST, SND2_DIAG_EVENT_STG, SND2_DIAG_DMA_STEP,
    SND2_DIAG_REFILL_TRIED
};

#endif
