#ifndef HSYNC_MANIFEST_H
#define HSYNC_MANIFEST_H

/* tools/hostdrv_deploy.py もこの十進定数を読む。
 * 表は 640 × 76 = 48,640 B。形式 2 の最長行はパス 63 B、u32 十進 2 個、
 * CRC 8 桁、空白 3 個、LF で 95 B。640 行でもヘッダに 4,735 B 残る。 */
#define HS_MAN_MAX 640
#define HS_MAN_TEXT_CAP 65535

#endif
