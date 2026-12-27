#ifndef OS32_G3D_TABLE_H
#define OS32_G3D_TABLE_H
#define G3D_SHLIB_VERSION 1
#define G3D_ENTRIES(X) X(init) X(open) X(close) X(info) X(state) X(texture) X(upload) X(mipmaps) X(program) \
    X(free) X(clear) X(draw_tlv) X(draw) X(matrix) X(lights) X(flush) X(frame) X(present) X(read) X(asm) X(fp_constant)
enum {
#define X(n) G3D_E_##n,
    G3D_ENTRIES(X)
#undef X
    G3D_NFUNC                                   /* 21 */
};
#endif
