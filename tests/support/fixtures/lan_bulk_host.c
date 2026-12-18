/* LAN_BULK_DESIGN §2・§3 と追記 2026-12-19 §2・§5.
 * Prefix the payload with its opcode in the vector table. */
#include "sys/net/bulk_wire.h"
#include "lan_bulk_vectors.inc"

struct sample {
    const u8 *wire;
    u8 encoded[1401];
    unsigned length;
    int bad;
};

static void field(struct sample *s, unsigned pos, unsigned width, u32 value)
{
    u8 *out = s->encoded + pos;
    const u8 *in = s->wire + pos;
    u32 decoded;
    if (width == 4) {
        le32_wr(out, value);
        decoded = le32_rd(in);
    } else if (width == 2) {
        le16_wr(out, value);
        decoded = le16_rd(in);
    } else {
        *out = (u8)value;
        decoded = *in;
    }
    if (decoded != value) s->bad = 1;
}

#define F(type, member, value) field(s, start + __builtin_offsetof(struct type, member), \
                                     sizeof(((struct type *)0)->member), value)

static void path(struct sample *s, u8 name)
{
    u16 len;
    const u8 *in = s->wire + s->length;
    if (bulk_get_field(in, 3, &len) != 3 || len != 1 || in[2] != name)
        s->bad = 1;
    s->length += bulk_put_field(s->encoded + s->length, &name, 1);
}

static void meta(struct sample *s, unsigned op, unsigned kind)
{
    unsigned start = 1;
    int list = kind == BULK_LIST;
    if (op == LINK_OP_FS_META) {
        F(bulk_meta, ver, BULK_VERSION);
        F(bulk_meta, kind, kind);
        F(bulk_meta, reserved, 0);
        F(bulk_meta, count, list ? 2 : 0);
        F(bulk_meta, cursor, list ? 0x1234 : 0);
        s->length += sizeof(struct bulk_meta);
        if (kind <= BULK_SAME_FILE && kind != BULK_SYNC) path(s, 'a');
        if (kind == BULK_RENAME || kind == BULK_SAME_FILE) path(s, 'b');
        return;
    }
    unsigned len = 0;
    switch (kind) {
    case BULK_STAT: len = sizeof(struct bulk_stat_record); break;
    case BULK_LIST: len = sizeof(struct bulk_list_record) + 1; break;
    case BULK_SAME_FILE: len = 1; break;
    case BULK_RESOURCE_CHECK:
    case BULK_RESOURCE_REFRESH: len = 4; break;
    }
    F(bulk_result, reserved, 0);
    F(bulk_result, status, kind ? 0 : (u32)-2);
    F(bulk_result, next_cursor, list ? 0x1235 : 0);
    F(bulk_result, count, len != 0);
    s->length += sizeof(struct bulk_result);
    if (!len) return;
    field(s, s->length, 2, len);
    start = s->length + 2;
    if (kind == BULK_STAT) {
        F(bulk_stat_record, kind, 1);
        F(bulk_stat_record, size, 0x12345678);
        F(bulk_stat_record, mtime, 0x76543210);
    } else if (list) {
        F(bulk_list_record, kind, 1);
        F(bulk_list_record, size, 0x12345678);
        F(bulk_list_record, name_len, 1);
        field(s, start + sizeof(struct bulk_list_record), 1, 'a');
    } else {
        field(s, start, len, len == 1 ? 1 : 0x12345678);
    }
    s->length = start + len;
}

static void frame(struct sample *s, unsigned op, unsigned kind)
{
    unsigned start = 1;
    field(s, 0, 1, op);
    s->length = 1;
    switch (op) {
    case LINK_OP_OPEN:
        F(bulk_open, ver, BULK_VERSION);
        F(bulk_open, direction, 1);
        F(bulk_open, flags, BULK_CREATE | BULK_TRUNC);
        F(bulk_open, nmax, 8);
        F(bulk_open, offset, 0x12345678);
        F(bulk_open, size, 0x1234);
        F(bulk_open, path_len, 1);
        F(bulk_open, rx_slots, 3);
        s->length += sizeof(struct bulk_open);
        field(s, s->length++, 1, 'a');
        break;
    case LINK_OP_OPENED:
        F(bulk_opened, status, 0);
        F(bulk_opened, reserved, 0);
        F(bulk_opened, id, 0x12345678);
        F(bulk_opened, size, 1);
        F(bulk_opened, nmax, 8);
        F(bulk_opened, mode, BULK_FINAL_INLINE);
        F(bulk_opened, rx_slots, 3);
        F(bulk_opened, data_len, 1);
        s->length += sizeof(struct bulk_opened);
        field(s, s->length++, 1, 'b');
        break;
    case LINK_OP_BULK_DATA:
        F(bulk_data, burst, 1);
        F(bulk_data, offset, 0x2800);
        F(bulk_data, len, 1);
        F(bulk_data, k, 2);
        F(bulk_data, n, 3);
        field(s, start + __builtin_offsetof(struct bulk_data, bytes), 1, 'c');
        s->length += sizeof(struct bulk_data);
        break;
    case LINK_OP_BULK_ACK:
        F(bulk_ack, base, kind ? 0x12345678 : 0x1234);
        F(bulk_ack, received, bulk_frame_bit(31) | bulk_frame_bit(2));
        F(bulk_ack, written, bulk_frame_bit(2));
        F(bulk_ack, grant, kind ? 0x12345698 : 0x1254);
        F(bulk_ack, status, (u32)-2);
        F(bulk_ack, failed_offset, 0x12345678);
        s->length += sizeof(struct bulk_ack);
        break;
    case LINK_OP_CLOSE:
        F(bulk_close, abort, 1);
        s->length += sizeof(struct bulk_close);
        break;
    case LINK_OP_CLOSED:
        F(bulk_closed, status, (u32)-2);
        F(bulk_closed, written_bytes, 0x12345678);
        s->length += sizeof(struct bulk_closed);
        break;
    case LINK_OP_PROBE:
        if (kind) {
            F(bulk_probe, base, 0x12345678);
            s->length += sizeof(struct bulk_probe);
        }
        break;
    default:
        meta(s, op, kind);
    }
}

int probe(void)
{
    const u8 field_bytes[] = {2, 0, 'a', 'b'};
    u16 len;
    for (unsigned available = 0; available < sizeof(field_bytes); available++)
        if (bulk_get_field(field_bytes, available, &len) != 0) return 1;

    for (unsigned i = 0; i < sizeof(vectors) / sizeof(vectors[0]); i++) {
        struct sample sample;
        sample.wire = vectors[i].bytes;
        sample.bad = 0;
        for (unsigned j = 0; j < sizeof(sample.encoded); j++) sample.encoded[j] = 0;
        frame(&sample, vectors[i].op, vectors[i].kind);
        if (sample.bad || sample.length != vectors[i].length) return 1;
        for (unsigned j = 0; j < sample.length; j++)
            if (sample.encoded[j] != sample.wire[j]) return 1;
    }
    return 0;
}
