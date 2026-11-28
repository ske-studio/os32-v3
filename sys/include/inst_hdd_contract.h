#ifndef INST_HDD_CONTRACT_H
#define INST_HDD_CONTRACT_H

#include "os32api.h"
#include "inst_target.h"

void inst_hdd_describe(KernelAPI *api, const InstTarget *t);
/* hd0 のマウントを外す (N6)。失敗・外れないなら負 (消去・format はしない。
 * umount を呼んだ後なら umount の sync による書き出しはあり得る)。
 * erase_needed ならその後で LBA 0/1 を 0 にして読み戻す (失敗は INCOMPLETE) */
int  inst_hdd_release(KernelAPI *api, InstTarget *t);
/* 書いた後の失敗の表示 (展開・sync の失敗にも呼び手が使う) */
void inst_hdd_incomplete(KernelAPI *api, const char *what, int rc);

#endif
