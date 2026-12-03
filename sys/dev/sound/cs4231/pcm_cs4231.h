/* ======================================================================== */
/*  PCM_CS4231.H — CS4231 (MATE-X PCM) 再生ドライバの決め事                 */
/*                                                                          */
/*  16 ビット・ステレオ・44.1k / 22.05kHz の**再生だけ** (票 §0)。単位は     */
/*  frame (左右 1 組 = 4 バイト)。録音・ミキサ・PIO・V86 提供は含まない。    */
/*                                                                          */
/*  票  : docs/tasks/v3/TASK_PCM_CS4231.md (設計 v10 Approved)              */
/*  典拠: Crystal CS4231A データシート **DS139PP2**                          */
/*        (docs/hw/crystal/cs4231a.pdf — gitignore のミラー。頁は本文に)     */
/*        docs/hw/undocumented/io_sound.md「PC-9821X･N内蔵型」               */
/*  土台: TASK_HAL_WIRING §1-1 割り込み / §1-2 8237 / §1-3 プール / §1-5 時計 */
/*                                                                          */
/*  [C4]: 数はここに 1 か所だけ置く。drivers/pcm_cs4231*.c に裸の数は書かない。*/
/*  試験: tools/tests/test_pcm_cs4231.py / 記録 tools/tests/pcm_cs4231_tdd.md */
/* ======================================================================== */

#ifndef PCM_CS4231_H
#define PCM_CS4231_H

#include "pcm_contract.h"
#include "time_units.h"
#include "os32_kapi_shared.h"   /* OS32_ERR_* (エラーは共通体系) */

/* ======================================================================== */
/*  1. I/O ポート (io_sound.md「PC-9821X･N内蔵型」の既定配置 0F40h〜)        */
/*     0C2Bh / 0C2Dh による再配置はしない (票 §4)。                         */
/* ======================================================================== */
#define PCM_PORT_ROUTE   0x0F40   /* 割り込み / DMA の経路 (W) */
#define PCM_PORT_WSSID   0x0F43   /* WSS ID (R。下位 6 ビット) */
#define PCM_PORT_R0      0x0F44   /* Index (INIT / MCE / TRD / IA4-0) */
#define PCM_PORT_R1      0x0F45   /* Data (間接レジスタ) */
#define PCM_PORT_R2      0x0F46   /* Status。**何を書いても INT が消える** */
#define PCM_PORT_R3      0x0F47   /* PIO — 使わない */

/* WSS INT5 is PIC IRQ12. Preserve the BIOS INT field. */
#define PCM_IRQ               12
#define PCM_IRQ_INT41         10
#define PCM_ROUTE_INT41_DMA1  0x1a
#define PCM_DMA_CHAN          1

/*  0F43h の WSS ID。下位 6 ビットが 000100b。 */
#define PCM_WSSID_MASK   0x3F
#define PCM_WSSID_VALUE  0x04

/*  R0 (0F44h) のビット (DS139PP2 p.19-21) */
#define PCM_R0_INIT      0x80   /* 1 = 初期化中。**全読みが 0x80、書きは無視** */
#define PCM_R0_MCE       0x40   /* Mode Change Enable */
#define PCM_R0_TRD       0x20   /* Transfer Request Disable — 使わない */
#define PCM_R0_IA_MASK   0x1F   /* IA4-0 (MODE2 のとき I0〜I31) */

/* ======================================================================== */
/*  2. 間接レジスタ (DS139PP2 §3.2)                                          */
/* ======================================================================== */
#define PCM_I_LDA        6    /* Left DAC (D7 LDM ミュート / D5-0 減衰) */
#define PCM_I_RDA        7    /* Right DAC */
#define PCM_I_FMT        8    /* Fs & Playback Data Format */
#define PCM_I_IFACE      9    /* Interface Configuration */
#define PCM_I_PINCTL     10   /* Pin Control */
#define PCM_I_ERRSTAT    11   /* Error Status (R/O) */
#define PCM_I_MODEID     12   /* MODE and ID */
#define PCM_I_BASE_HI    14   /* Playback Base 上位。**書くとロードされる** */
#define PCM_I_BASE_LO    15   /* Playback Base 下位 */
#define PCM_I_ALTFEAT1   16   /* Alternate Feature Enable I (MODE2) */
#define PCM_I_ALTSTAT    24   /* Alternate Feature Status (MODE2) */
#define PCM_I_VERSION    25   /* Version / ID (MODE2) */

/*  I6 / I7: D7 = LDM/RDM (ミュート)、D5-0 = 減衰 (1.5dB 刻み、0 = 0dB)。 */
#define PCM_DA_ATT_MASK  0x3F
#define PCM_DA_ATT_MAX   0x3F
#define PCM_DA_MUTE      0x80

/*  I8: D7-D5 = FMT1:FMT0:C/L (16 ビット LE 2 の補数 = 010)、D4 = S/M (ステレオ
 *  = 1) → 上位 nibble 0x5。D3-D1 = CFS、D0 = C2SL (1 = XTAL2 16.9344MHz)。
 *  44.1k = XTAL2 / 384 → CFS 5 → 0x5B、22.05k = XTAL2 / 768 → CFS 3 → 0x57
 *  (DS139PP2 p.33)。**XTAL2 の無い機械では出ない** (票 E6)。 */
#define PCM_FMT_44100    0x5B
#define PCM_FMT_22050    0x57

/*  I9: D4:D3 = CAL1:CAL0、D0 = PEN。CAL/SDC/PPIO は **MCE 中しか書けない**
 *  (DS139PP2 p.34)。0x08 = CAL 1 (Converter calibration、136 サンプル周期) —
 *  CS4231 (V=100) では 0x10 (DAC だけ) が予約なので両版に共通な値を採る。 */
#define PCM_IFACE_CAL1   0x08
#define PCM_IFACE_PEN    0x01

/*  I10: D1 = IEN (割り込みピン許可)。他は 0。 */
#define PCM_PINCTL_IEN   0x02

/*  I11 (R/O): D5 = ACI (校正中)、D4 = DRS (PDRQ/CDRQ 動作中)。
 *  **0x80 は「ACI=0」ではない** — INIT / 再同期中の読みは全部 0x80。 */
#define PCM_ERR_ACI      0x20
#define PCM_ERR_DRS      0x10

/*  I12: D6 = MODE2 (I16〜I31 が見える)、D3-0 = ID3-0 = 1010b。 */
#define PCM_MODE2        0x40
#define PCM_ID_MASK      0x0F
#define PCM_ID_VALUE     0x0A

/*  I14 / I15 = Playback Base。**NS - 1** (NS = 割り込み間の frame 数)。
 *  半バッファ 2048 frame なので 2047 = 0x07FF。**I15 → I14 の順**に書く。 */
#define PCM_BASE_LO_2048 0xFF
#define PCM_BASE_HI_2048 0x07

/*  I16: D0 = DACZ (アンダーランで 0 を出す)、D5 = SPE。**SPE=0** を MCE 中に
 *  書く (BIOS の旧設定で 1 だと DAC がシリアル入力を使う)。 */
#define PCM_ALT1_DACZ    0x01

/*  I24: D4 = PI (再生 DMA カウントの割り込み)。0 を書けば消える。 */
#define PCM_ALT_PI       0x10

/*  I25: V2-0 = D7-D5。100 = CS4231、101 = CS4231A (DS139PP2 p.36/38)。 */
#define PCM_VER_MASK     0xE0
#define PCM_VER_CS4231   0x80
#define PCM_VER_CS4231A  0xA0
#define PCM_VER_SHIFT    5

/* ======================================================================== */
/*  3. リングとステージングの寸法 (票 §2-1)                                  */
/* ======================================================================== */
#define PCM_RING_FRAMES    4096U
#define PCM_HALF_FRAMES    2048U
#define PCM_RING_BYTES     (PCM_RING_FRAMES * PCM_FRAME_BYTES)   /* 16KB */
#define PCM_POOL_ALIGN     4096U

/*  補充の余裕。装置の現在位置から半分の末尾まで**これ以上**あるときだけ
 *  写す (512 frame = 11.6ms @44.1k。コピー 8KB + I/O の最悪より十分長い)。 */
#define PCM_REFILL_MARGIN  512U

/*  待ちの期限 (tick = 10ms)。全部 IF=1 の poll。 */
#define PCM_WAIT_TICKS     5U   /* INIT / 再同期 / ACI (foreground) */
#define PCM_STOP_TICKS     3U   /* DRS の落ちるのを tick で待つ */
/*  時間の単位。tick は PIT 100Hz (1-0 の後はどちらのクロックでも 10ms)。
 *  PCM_US_PER_TICK は sys_time_now が取れないときの µs 時計の代用。 */
#define PCM_MS_PER_TICK    10U
#define PCM_US_PER_TICK    10000U
#define PCM_MS_PER_SEC     1000U

/* ------------------------------------------------------------------------ */
/*  診断 (kernel.map から読む。E3 の切り分け) — 番号の意味                   */
/* ------------------------------------------------------------------------ */
/* pcm_diag_fault_site: どこで FAULTED になったか (最初の 1 回だけ残す)。 */
#define PCM_DIAG_FAULT_RECLAIM   6   /* reclaim / close が証拠なしで解放 */
/*  5. ポート書きの列 (純粋部が組み、sys/dev/sound/cs4231/pcm_cs4231.c が実行する)        */
/*                                                                          */
/*  順序そのものを試験で固定するために、列を**データ**にする。               */
/* ======================================================================== */
#define PCM_OP_END         0
/*  REG: a = Index に書く値 (**bit6 = MCE を立てたまま**にするかを含む)、
 *  b = Data。素の idx なら MCE は落ちる。ハードの R0 の並びそのもの。 */
#define PCM_OP_REG         1
/*  PORT: a = 0F40h からのオフセット (0 = 経路、4 = R0、6 = R2)、b = 値。
 *  R0 だけを書く「MCE を落とす」も、R2 に書いて INT を消すのもこれ。 */
#define PCM_OP_PORT        2
#define PCM_OP_WAIT_INIT   3   /* R0 != 0x80 になるまで */
#define PCM_OP_WAIT_ACI    4   /* I11 の ACI が落ちるまで */
#define PCM_OP_WAIT_DRS    5   /* R0 != 0x80 を確かめてから I11 の DRS = 0 */
#define PCM_OP_CHK_MODE2   6   /* I12 を読み戻して MODE2 を確認 */
#define PCM_OP_DMA_MASK    7
#define PCM_OP_DMA_UNMASK  8
#define PCM_OP_DMA_SETUP   9   /* dma_chan_setup(1, ring, 16KB, FROM_MEM, CYCLIC) */
#define PCM_OP_ACK_TC      14  /* dma_chan_ack_tc (診断) */
/*  PI の ack は専用の op を作らない — `PCM_OP_REG` で I24 に 0 を書くのが
 *  まさにそれ (DS139PP2 p.39)。op を 1 つ減らすと実行側の分岐も 1 つ減る。 */

/*  PORT の a (0F40h からのオフセット)。 */
#define PCM_POFS_ROUTE     0
#define PCM_POFS_R0        4
#define PCM_POFS_R2        6

#define PCM_SEQ_MAX        20  /* いちばん長い列 (init) が収まる長さ */

struct pcm_op {
    u8 kind;
    u8 a;
    u8 b;
};

int pcm_fmt_for_rate(u32 rate, u8 *fmt);
u32 pcm_pos_frames(u32 bytes_left);
int pcm_seq_prologue(const struct pcm_op **out);
int pcm_seq_init(u8 fmt, struct pcm_op *out);
int pcm_seq_restart(const struct pcm_op **out);

#endif /* PCM_CS4231_H */
