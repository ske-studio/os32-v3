#ifndef FSCK_MSG_H
#define FSCK_MSG_H
#ifdef FSCK_OS32
#include "msg/os32_msg.h"
#include "msg_fsck.h"
#define FSCK_MSG(key, fallback, ...) os32_msg_printf(key, __VA_ARGS__)
#else
#define FSCK_MSG(key, fallback, ...) fsck_printf(fallback, __VA_ARGS__)
#endif
#endif
