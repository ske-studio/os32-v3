#include "sys/net/bulk_wire.h"
#include "lan_bulk_vectors.inc"

int probe(void)
{
    for (unsigned i = 0; i < sizeof(vectors) / sizeof(*vectors); i++) {
        const u8 *p = vectors[i].bytes + 1;
        unsigned n = vectors[i].length - 1;
        if (p[-1] != vectors[i].op) return 1;
        switch (vectors[i].op) {
        case LINK_OP_S_OPEN:
            if (n != 3 || p[0] != vectors[i].kind ||
                p[1] != (p[0] == XS_FILE_W ? XS_TRUNC : 0) || p[2] != 'x') return 2;
            break;
        case LINK_OP_S_OPENED: {
            const struct xs_opened *o = (const void *)p;
            if (n != sizeof(*o) || (i32)le32_rd(o->status) != -11 ||
                le32_rd(o->size_lo) != 0x12345678 || le32_rd(o->size_hi) != 1 ||
                le32_rd(o->mtime_lo) != 0x11223344 || le32_rd(o->mtime_hi) != 5) return 3;
            break;
        }
        case LINK_OP_S_DATA:
            if (n != XS_DATA_BYTES || XS_F_PUSH != 1) return 4;
            break;
        case LINK_OP_S_WANT:
            if (n != 4 || le32_rd(p) != 0x12345678 || XS_F_RESTART != 1) return 5;
            break;
        }
    }
    return 0;
}
