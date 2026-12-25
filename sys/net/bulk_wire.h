#ifndef OS32_NET_BULK_WIRE_H
#define OS32_NET_BULK_WIRE_H

#include "endian_le.h"

enum { LINK_OP_S_OPEN = 21, LINK_OP_S_OPENED, LINK_OP_S_DATA, LINK_OP_S_WANT };
enum { XS_FILE_R = 1, XS_IMAGE_R, XS_FILE_W };
enum { XS_TRUNC = 1, XS_ORG = 2 /* S_OPEN oflags */, XS_F_RESTART = 1 /* S_WANT */, XS_F_PUSH = 1 /* S_DATA to host */ };
#define XS_DATA_BYTES 1024u
#define XS_PF_FRAMES 16u
#define XS_PF_BYTES (XS_PF_FRAMES * XS_DATA_BYTES)
struct xs_opened { u8 status[4], size_lo[4], size_hi[4], mtime_lo[4], mtime_hi[4]; } __attribute__((packed));

#endif
