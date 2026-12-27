#ifndef KBD_CONTRACT_H
#define KBD_CONTRACT_H
/* キーボードの従来の口 (cooked/raw のリングと状態)。実体はドライバ (drivers/input/kbd*.c) と
 * 入力の HAL (input/hal/legacy_*.c)、使い手は IME・KAPI・GUI。キーコードは sys/include/kbd.h。 */
#include "types.h"
#include "kbd.h"
#include "os32_kapi_shared.h"   /* KbdDiag / KbdDiagLogEnt */

#define KBD_BUF_SIZE  128
void kbd_init(void);
/* 診断カウンタを写す (KAPI v62、`kbdstat`)。0 = 成功 / OS32_ERR_INVAL = out が NULL。
 * 並びは sdk/include/os32/os32_kapi_shared.h の KbdDiag (24 バイト)。 */
int  kbd_diag(KbdDiag *out);
/* 受信記録を写す (KAPI v67、`kbdstat -w`、票 TASK_KBD_NAV §3)。after_seq より新しい
 * KbdDiagLogEnt を古い順に最大 max 件 (KBD_DLOG_CAP で頭打ち)。戻り = 件数 /
 * OS32_ERR_INVAL (out が NULL・max <= 0)。 */
int  kbd_diag_log(u32 after_seq, KbdDiagLogEnt *out, int max);
#define KBD_RSHELL_TIMEOUT_SEC 30
void kbd_set_gui_mode(int on);/* GUI (WM 常駐) 中は cooked リングに積まない (K2-B)。sys/kern/gui.c だけが呼ぶ */

/* シフトキー状態 */
extern volatile u8 kbd_shift_state;
/* Internal: discard coalesced CTRL+STOP makes after an ABORTED owner exit. */
void kbd_discard_stop(void);
void kbd_stop_mouse_sample(u8 buttons);

#endif
