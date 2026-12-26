/* ======================================================================== */
/*  FM.C — PC-9801-26K (YM2203/OPN) FM音源ドライバ                         */
/*                                                                          */
/*  snddrv (DOS版, 動作確認済み) からOS32 (32ビットプロテクトモード) に移植   */
/*  変更点: conio.h → インラインASM, memset → 不使用                       */
/*                                                                          */
/*  出典: PC9800Bible §2-13, snddrv/src/opn.c, fm.c, ssg.c                 */
/* ======================================================================== */

#include "fm.h"
#include "opn_chip.h"
#include "io.h"
#include "memmap.h"

#define OPN_ADDR_WAIT_COUNT 6
#define OPN_DATA_WAIT_COUNT 20

/* ======================================================================== */
/*  OPN低レベルI/O — snddrv/src/opn.c 移植                                 */
/* ======================================================================== */

/* BUSY 待ちの上限。1 周 ≈ 1µs (inp) なので 10000 回 ≈ 10ms。
 * OPN の BUSY は通常数µs で落ちる。落ちないのは音源が居ない/固まって
 * いる場合で、無期限スピンだとカーネルがハングする。 */
#define OPN_BUSY_TIMEOUT  10000UL

static int opn_ready(void)
{
    for (u32 i = 0; i < OPN_BUSY_TIMEOUT; ++i)
        if (!(inp(OPN_STATUS) & OPN_BUSY)) return 1;
    return 0;
}

/* OPNレジスタ書込み
 * PC9800Bible推奨手順:
 * 1. BUSYフラグ確認
 * 2. アドレス送信 + ウェイト6回
 * 3. データ送信 + ウェイト20回
 *
 * アドレスラッチ→データ送信の 2 段階なので、途中で割り込まれて別の
 * opn_write_checked が走るとレジスタ番号が化ける。レジスタ選択からデータ転送までを irq_save で保護する。 */
static int opn_write_checked(uchar reg, uchar val)
{
    unsigned int flags;
    flags = irq_save();

    if (!opn_ready()) {
        /* 音源が応答しない。書いても捨てられるだけなので諦める */
        irq_restore(flags);
        return 0;
    }

    /* アドレス送信 */
    outp(OPN_ADDR, reg);

    /* ウェイト: 約 3.6μs */
    io_wait_n(OPN_ADDR_WAIT_COUNT);

    if (!opn_ready()) {
        irq_restore(flags);
        return 0;
    }
    /* データ送信 */
    outp(OPN_DATA, val);

    /* データ書込み後のウェイト: 約 12μs */
    io_wait_n(OPN_DATA_WAIT_COUNT);

    irq_restore(flags);
    return 1;
}

void (*fm_write_failed)(void);

static int legacy_write(uchar reg, uchar val)
{
    if (opn_write_checked(reg, val))
        return 1;
    if (fm_write_failed) fm_write_failed();
    return 0;
}

static void fm_note_off(int ch)
{
    if (ch < 0 || ch >= OPN_CHANNEL_COUNT) return;

    (void)legacy_write(OPN_REG_KEY_ONOFF, (uchar)(0x00 | ch));
}

/* FM全チャンネルKey-OFF */
void fm_all_off(void)
{
    fm_note_off(0);
    fm_note_off(1);
    fm_note_off(2);
}

/* ======================================================================== */
/*  SSG音源 — snddrv/src/ssg.c 移植                                       */
/* ======================================================================== */

void ssg_all_off(void)
{
    for (int ch = 0; ch < OPN_CHANNEL_COUNT; ++ch)
        if (!legacy_write(SSG_REG_VOL_A + (uchar)ch, 0)) return;
    (void)legacy_write(SSG_REG_MIXER, SSG_MIXER_ALL_OFF | SSG_MIXER_IO_FLAG);
}
