#ifndef INST_HDD_CONTRACT_H
#define INST_HDD_CONTRACT_H

#include "os32api.h"
#include "inst_target.h"

void inst_hdd_describe(KernelAPI *api, const InstTarget *t);
/* 対象のマウントを外す。失敗時は format しない。umount は sync を伴う。 */
int  inst_hdd_release(KernelAPI *api, InstTarget *t);
/* 書いた後の失敗の表示 (展開・sync の失敗にも呼び手が使う) */
void inst_hdd_incomplete(KernelAPI *api, const char *what, int rc);

#endif
