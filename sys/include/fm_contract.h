/* Shared FM contract; device registers remain in drivers/. */
#ifndef FM_CONTRACT_H
#define FM_CONTRACT_H
#include "types.h"
/* ======== 型定義 ======== */
typedef unsigned char uchar;

/* FM and SSG each have channels 0 through 2 on YM2203. */
#define OPN_CHANNEL_COUNT 3

/* ======== 公開API ======== */

#ifdef TICK_PROBE
int fm_diag_irq_setting(void);
#endif

/* FM音源 */
void fm_all_off(void);

/* SSG音源 */
void ssg_v86_all_off(void);

#endif
