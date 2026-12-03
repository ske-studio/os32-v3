/* CS4231 format, DMA position, and register sequences. */
#include "pcm_cs4231.h"

int pcm_fmt_for_rate(u32 rate, u8 *fmt)
{
    if (!fmt) return OS32_ERR_INVAL;
    if (rate == PCM_RATE_44100) { *fmt = PCM_FMT_44100; return 0; }
    if (rate == PCM_RATE_22050) { *fmt = PCM_FMT_22050; return 0; }
    return OS32_ERR_INVAL;
}

/* 残バイト数 → リング全体の frame 番号 (0..4095)。 */
u32 pcm_pos_frames(u32 bytes_left)
{
    u32 pos;

    pos = (PCM_RING_BYTES - (bytes_left % PCM_RING_BYTES)) % PCM_RING_BYTES;
    return pos / PCM_FRAME_BYTES;
}

#define OP(k, a, b)  { (u8)(k), (u8)(a), (u8)(b) }

/* open の (2)〜(4): 先に新しい経路を結び、BIOS の旧設定の要因を止める。
 * **detach 状態 (0F40h = 0) で装置レジスタを書かない**ので経路が先。 */
static const struct pcm_op seq_prologue[] = {
    OP(PCM_OP_PORT, PCM_POFS_R2, 0),
    OP(PCM_OP_REG, PCM_I_IFACE, PCM_IFACE_CAL1),      /* PEN=0 */
    OP(PCM_OP_REG, PCM_I_PINCTL, 0)                   /* IEN=0 */
};

/* open の (8)〜(10): 初期化列 + DMA の積み + Playback Base。
 * I8 の値だけ呼び出しごとに差し替える (SEQ_INIT_FMT_AT)。 */
#define SEQ_INIT_FMT_AT  3
static const struct pcm_op seq_init[] = {
    OP(PCM_OP_WAIT_INIT, 0, 0),
    OP(PCM_OP_REG, PCM_I_MODEID, PCM_MODE2),
    OP(PCM_OP_CHK_MODE2, 0, 0),
    OP(PCM_OP_REG, PCM_R0_MCE | PCM_I_FMT, PCM_FMT_44100),         /* ← 差し替え */
    OP(PCM_OP_WAIT_INIT, 0, 0),                       /* クロックの再同期 */
    OP(PCM_OP_REG, PCM_R0_MCE | PCM_I_IFACE, PCM_IFACE_CAL1),
    OP(PCM_OP_REG, PCM_R0_MCE | PCM_I_ALTFEAT1, PCM_ALT1_DACZ),    /* DACZ=1、SPE=0 */
    OP(PCM_OP_PORT, PCM_POFS_R0, PCM_I_IFACE),
    OP(PCM_OP_WAIT_INIT, 0, 0),                       /* MCE を落とした後 */
    OP(PCM_OP_WAIT_ACI, 0, 0),
    OP(PCM_OP_REG, PCM_I_LDA, 0),
    OP(PCM_OP_REG, PCM_I_RDA, 0),
    OP(PCM_OP_REG, PCM_I_ALTSTAT, 0),
    OP(PCM_OP_REG, PCM_I_PINCTL, PCM_PINCTL_IEN),
    OP(PCM_OP_DMA_SETUP, 0, 0),
    OP(PCM_OP_REG, PCM_I_BASE_LO, PCM_BASE_LO_2048),
    OP(PCM_OP_REG, PCM_I_BASE_HI, PCM_BASE_HI_2048)
};

/* RS_RESTART: mask 状態で組み直してから unmask → PEN=1 → IEN=1。 */
static const struct pcm_op seq_restart[] = {
    OP(PCM_OP_DMA_MASK, 0, 0),
    OP(PCM_OP_DMA_SETUP, 0, 0),
    OP(PCM_OP_REG, PCM_I_BASE_LO, PCM_BASE_LO_2048),
    OP(PCM_OP_REG, PCM_I_BASE_HI, PCM_BASE_HI_2048),
    OP(PCM_OP_ACK_TC, 0, 0),
    OP(PCM_OP_REG, PCM_I_ALTSTAT, 0),
    OP(PCM_OP_DMA_UNMASK, 0, 0),
    OP(PCM_OP_REG, PCM_I_IFACE, PCM_IFACE_CAL1 | PCM_IFACE_PEN),
    OP(PCM_OP_REG, PCM_I_PINCTL, PCM_PINCTL_IEN)
};

#define SEQ_N(t)  ((int)(sizeof(t) / sizeof((t)[0])))

int pcm_seq_prologue(const struct pcm_op **out)
{
    *out = seq_prologue;
    return SEQ_N(seq_prologue);
}

int pcm_seq_restart(const struct pcm_op **out)
{
    *out = seq_restart;
    return SEQ_N(seq_restart);
}

/* I8 の値だけ呼び出しごとに変わるので、ここだけ写して差し替える。 */
int pcm_seq_init(u8 fmt, struct pcm_op *out)
{
    int i;

    for (i = 0; i < SEQ_N(seq_init); i++) out[i] = seq_init[i];
    out[SEQ_INIT_FMT_AT].b = fmt;
    return SEQ_N(seq_init);
}
