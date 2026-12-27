#include "../../userland/lib/g3d/g3d_int.h"

static volatile OS32Import library __attribute__((section(".os32_imports"), aligned(4))) =
    {"libos32g3d", G3D_SHLIB_VERSION, 0};

static const G3D_Host host = {
    gfx2_draw_ident, gfx2_draw_screen, gfx2_draw_screen_info, gfx2_draw_create,
    gfx2_draw_free, gfx2_draw_copy, gfx2_draw_present, gfx2_draw_flush, gfx2_draw_flip
};

static const u32 *entries(void)
{
    static const u32 *table;
    static int checked;
    if (!checked) {
        const OS32ShlibHeader *h = (const OS32ShlibHeader *)library.base;
        checked = 1;
        if (h->magic != OS32_SHLIB_MAGIC || h->version != G3D_SHLIB_VERSION ||
            h->_rsvd[0] != OS32_SHLIB_PROTOCOL || h->nfunc != G3D_NFUNC) return NULL;
        table = (const u32 *)(h + 1);
        ((__typeof__(&g3d_e_init))table[G3D_E_init])(kapi);
    }
    return table;
}

#define CALL(name, ...) do { \
    const u32 *table = entries(); \
    if (!table) return OS32_ERR_VERSION; \
    return ((__typeof__(&g3d_e_##name))table[G3D_E_##name])(__VA_ARGS__); \
} while (0)

int g3d_open(GX *g, int w, int h, unsigned long want, G3D **out)
{
    CALL(open, &host, g, w, h, want, out);
}

int g3d_close(G3D *d)
{
    CALL(close, d);
}

int g3d_info(G3D *d, unsigned long *route, GFX2_Caps *caps)
{
    CALL(info, d, route, caps);
}

int g3d_state(G3D *d, const GFX2_ExtHeader *record)
{
    CALL(state, d, record);
}

int g3d_texture(G3D *d, const GFX2_SurfaceSpec *spec, unsigned long *id)
{
    CALL(texture, d, spec, id);
}

int g3d_upload(G3D *d, unsigned long id, unsigned long level, unsigned long face, unsigned long slice,
               const void *pixels, unsigned long pitch)
{
    CALL(upload, d, id, level, face, slice, pixels, pitch);
}

int g3d_mipmaps(G3D *d, unsigned long id)
{
    CALL(mipmaps, d, id);
}

int g3d_program(G3D *d, const GFX2_3dProgram *head, const unsigned long *code,
                const G3D_AsmConst *consts, unsigned long nconst, unsigned long *id)
{
    CALL(program, d, head, code, consts, nconst, id);
}

int g3d_free(G3D *d, unsigned long id)
{
    CALL(free, d, id);
}

int g3d_clear(G3D *d, unsigned long mask, unsigned long argb, float depth, unsigned long stencil)
{
    CALL(clear, d, mask, argb, depth, stencil);
}

int g3d_draw_tlv(G3D *d, unsigned long prim, const G3D_TLV *v, unsigned long n,
                 const unsigned short *index, unsigned long ni)
{
    CALL(draw_tlv, d, prim, v, n, index, ni);
}

int g3d_draw(G3D *d, unsigned long prim, const G3D_Vertex *v, unsigned long n,
             const unsigned short *index, unsigned long ni)
{
    CALL(draw, d, prim, v, n, index, ni);
}

int g3d_matrix(G3D *d, unsigned long which, const G3D_Mat *m)
{
    CALL(matrix, d, which, m);
}

int g3d_lights(G3D *d, const G3D_Light *l, unsigned long n, const G3D_Material *m)
{
    CALL(lights, d, l, n, m);
}

int g3d_flush(G3D *d)
{
    CALL(flush, d);
}

int g3d_frame(G3D *d, unsigned long *sid)
{
    CALL(frame, d, sid);
}

int g3d_present(G3D *d, int x, int y)
{
    CALL(present, d, x, y);
}

int g3d_read(G3D *d, int x, int y, int w, int h, unsigned long *argb)
{
    CALL(read, d, x, y, w, h, argb);
}

int g3d_asm(unsigned long stage, const char *text, GFX2_3dProgram *head, unsigned long *code,
            unsigned long max_words, G3D_AsmConst *consts, unsigned long *nconst)
{
    CALL(asm, stage, text, head, code, max_words, consts, nconst);
}

int g3d_fp_constant(G3D *d, unsigned long id, const char *name, const float v[4])
{
    CALL(fp_constant, d, id, name, v);
}
