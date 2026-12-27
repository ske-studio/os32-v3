#ifndef INST_TARGET_H
#define INST_TARGET_H

#include "platform_install_layout.h"

typedef struct {
    HdprepPlan plan;
    int        root_number;   /* 保存する表の起動区画 (1 始まり、無ければ 0) */
    int        mode;          /* INST_MODE_* (erase_needed なら INST_MODE_EMPTY) */
    int        mounts;        /* dev_mount_count(plan.drive) */
    char       umount[5];     /* 外す prefix。空なら無し */
    const char *erase_description;
    int        erase_needed;  /* 表が使えない: y の後に ERASE を受けて置き換える */
    int        erase_code;    /* erase_needed の理由 (inst_classify の負の値) */
} InstTarget;

#endif
