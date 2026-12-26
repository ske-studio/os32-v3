/* Pure printf attribute conversion; raw console attributes bypass this. */
#ifndef CONSOLE_ATTR_H
#define CONSOLE_ATTR_H

#include "types.h"

/* テキストアトリビュートビット — PC9800Bible §2-6-1 図2-25 */
#define TATTR_SECRET         0x00   /* D0: シークレット (0=表示) */
#define TATTR_VISIBLE        0x01   /* D0: 表示 */
#define TATTR_BLINK          0x02   /* D1: ブリンク (点滅) */
#define TATTR_REVERSE        0x04   /* D2: リバース (反転) */
#define TATTR_UNDERLINE      0x08   /* D3: アンダーライン */
#define TATTR_VLINE          0x10   /* D4: バーチカルライン/簡易グラフ */
#define TATTR_B_BLUE         0x20   /* D5: 青 */
#define TATTR_B_RED          0x40   /* D6: 赤 */
#define TATTR_B_GREEN        0x80   /* D7: 緑 */

/* よく使う色+属性の組み合わせ */
#define TATTR_WHITE          0xE1   /* 白 (GRB=111) + 表示 */
#define TATTR_CYAN           0xA1   /* 水色 (GB=11) + 表示 */
#define TATTR_YELLOW         0xC1   /* 黄色 (GR=11) + 表示 */
#define TATTR_GREEN          0x81   /* 緑 (G=1) + 表示 */
#define TATTR_RED            0x41   /* 赤 (R=1) + 表示 */
#define TATTR_GRAY           0x01   /* 灰色 (表示のみ、色は白またはグレーとして扱われる) */
#define TATTR_BLACK          0x00   /* 黒 (非表示/シークレット) */

u8 con_backend_printf_attr(u8 input);

#endif /* CONSOLE_ATTR_H */
