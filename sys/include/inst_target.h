#ifndef INST_TARGET_H
#define INST_TARGET_H

#include "platform_install_layout.h"

typedef struct {
    HdprepPlan plan;
    int        root_number;   /* 保存する表の起動区画 (1 始まり、無ければ 0) */
    int        mode;          /* INST_MODE_* (erase_needed なら INST_MODE_EMPTY) */
    int        mounts;        /* 検査の時点の dev_mount_count(0) */
    int        umount_hd0;    /* hd0 は /hd0 に 1 つだけマウントされている (外す) */
    const char *erase_description;
    int        erase_needed;  /* 表が使えない: y の後に ERASE を受けてから消す */
    int        erase_code;    /* erase_needed の理由 (inst_classify の負の値) */
    int        erased;        /* この実行で ERASE を受けて LBA 0/1 をゼロにした */
} InstTarget;

#endif
