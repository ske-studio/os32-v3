#ifndef OS32_NET_BULK_WIRE_H
#define OS32_NET_BULK_WIRE_H

#include "endian_le.h"

/* LAN_BULK_DESIGN §2, §3. After the existing 20-byte link header.
 * Use byte offsets or copy into these layouts. Use le16/32_rd/wr for integers. */
enum {
    LINK_OP_OPEN = 12, LINK_OP_OPENED, LINK_OP_BULK_DATA, LINK_OP_BULK_ACK,
    LINK_OP_CLOSE, LINK_OP_CLOSED, LINK_OP_PROBE, LINK_OP_FS_META, LINK_OP_FS_RESULT
};

enum {
    BULK_STAT = 1, BULK_LIST, BULK_MKDIR, BULK_RMDIR, BULK_UNLINK, BULK_RENAME,
    BULK_SYNC, BULK_UNLINK_TARGET, BULK_SAME_FILE, BULK_RESOURCE_CHECK,
    BULK_RESOURCE_REFRESH
};

#define BULK_VERSION 1
#define BULK_CREATE 1
#define BULK_TRUNC 2
#define BULK_FINAL_INLINE 1
#define BULK_DATA_SIZE 1024
#define BULK_WINDOW_BITS 32

struct bulk_open {
    u8 ver, direction, flags, nmax;
    u8 offset[4], size[4], path_len[2], rx_slots[2];
} __attribute__((packed)); /* followed by path bytes */

struct bulk_opened {
    u8 status[4], id[4], size[4], nmax, mode, rx_slots[2], data_len[2], reserved[2];
} __attribute__((packed)); /* followed by data_len inline bytes */

struct bulk_data {
    u8 burst[4], offset[4], len[2], k, n, bytes[BULK_DATA_SIZE];
} __attribute__((packed)); /* unused tail zero */

struct bulk_ack {
    u8 base[4], received[4], written[4], grant[4], status[4], failed_offset[4];
} __attribute__((packed)); /* grant is an exclusive absolute frame number */

static inline u32 bulk_frame_bit(unsigned relative_frame)
{
    return 1UL << relative_frame; /* frame - base in 0..31 */
}

struct bulk_close { u8 abort[4]; } __attribute__((packed));
struct bulk_closed { u8 status[4], written_bytes[4]; } __attribute__((packed));
struct bulk_probe { u8 base[4]; } __attribute__((packed)); /* nonzero transfer ID, 4 bytes */

struct bulk_meta {
    u8 ver, kind, reserved[2], count[4], cursor[4];
} __attribute__((packed));

struct bulk_result {
    u8 status[4], next_cursor[4], count[2], reserved[2];
} __attribute__((packed));

/* Each path and each result record starts with its byte length (u16 LE).
 * stat/list/mkdir/rmdir/unlink/unlink_target take one path, rename/same_file
 * take two, sync/resource_check/resource_refresh take none.
 * stat and list retain the serialfs record fields. same_file returns one u8,
 * resource_check/refresh one LE u32. Other successes and all errors have
 * no records. list uses count/cursor for pagination. */
/* Caller supplies room for the complete field before writing. Return its
 * total wire length so consecutive paths/records can be appended directly. */
static inline unsigned bulk_put_field(u8 *out, const u8 *bytes, u16 len)
{
    le16_wr(out, len);
    for (unsigned i = 0; i < len; i++) out[2 + i] = bytes[i];
    return 2u + len;
}

/* A zero return means the length prefix or its body is truncated. */
static inline unsigned bulk_get_field(const u8 *in, unsigned available, u16 *len)
{
    if (available < 2) return 0;
    unsigned size = le16_rd(in);
    if (size > available - 2) return 0;
    *len = (u16)size;
    return 2u + size;
}

struct bulk_stat_record { u8 kind, size[4], mtime[4]; } __attribute__((packed));
struct bulk_list_record { u8 kind, size[4], name_len; } __attribute__((packed));

#endif
