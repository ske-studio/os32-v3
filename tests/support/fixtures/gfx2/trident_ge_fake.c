/* TGUI solid lines and BLTs. Decode the latched registers, independently of
 * the driver's XAA ROP table and the HAL software pixel routines. */
#include "trident_ge_fake.h"

enum ge_rule ge_rule;
u32 ge_fills, ge_copies, ge_scan, ge_solid, ge_reads, ge_offsets[16];

static u32 word(struct trident_fake *chip, u32 offset)
{
    return chip->regs[offset] | ((u32)chip->regs[offset+1] << 8);
}

int ge_fake_write(void *ctx, enum trident_space space, u32 off, u8 value)
{
    struct trident_fake *chip = ctx;
    int rc = trident_fake_io.write8(ctx, space, off, value);
    if (rc || space != TRI_SPACE_REGS || off != 0x2124) return rc;
    u32 x = word(chip, 0x2138), y = word(chip, 0x213a);
    u32 w = word(chip, 0x2140)+1, h = word(chip, 0x2142)+1;
    u32 flags = word(chip, 0x2128);
    bool copy = (flags & ~0x300u) == 4;
    bool line = value == 4 && (flags & ~0x700u) == 0xc000;
    if ((!line && value != 1) || word(chip, 0x2122) != 0x104 ||
        (!line && !copy && flags != 0x4020 && flags != 0x4000)) return TRI_E_INVAL;
    u32 sx = word(chip, 0x213c), sy = word(chip, 0x213e);
    int dx = flags & 0x200 ? -1 : 1, dy = flags & 0x100 ? -1 : 1;
    if (copy) {
        ++ge_copies;
        ge_scan = flags & 0x300;
    } else {
        ++ge_fills;
        ge_solid = flags;
    }
    u8 fg = chip->regs[0x212c], mix = chip->regs[0x2127];
    /* DIM stores both fields minus one. Sign extend the 12-bit error. */
    int error = (int)((w & 0xfff) ^ 0x800) - 0x800;
    /* The decoded error is one below the software error. Advance the
       first addition by one iteration, or include software ties. */
    if (ge_rule == GE_ADD_FIRST) error += (i16)sy;
    if (ge_rule == GE_TIE) ++error;
    if (line) w = 1;
    for (u32 j = 0; j < h; ++j) {
        for (u32 i = 0; i < w; ++i) {
            u32 col = x+i*dx, row = line ? y : y+j*dy;
            if (col >= 1024 || row >= TRI_FAKE_REAL_BYTES/1024) return TRI_E_INVAL;
            u8 *dst = chip->vram + row*1024 + col;
            if (copy) {
                col = sx+i*dx; row = sy+j*dy;
                if (col >= 1024 || row >= TRI_FAKE_REAL_BYTES/1024) return TRI_E_INVAL;
                fg = chip->vram[row*1024 + col];
            }
            u8 out = 0;
            for (int bit = 0; bit < 8; ++bit) {
                int index = ((fg >> bit) & 1)*(copy ? 2 : 4) + ((*dst >> bit) & 1);
                out |= ((mix >> index) & 1) << bit;
            }
            *dst = out;
        }
        if (line) {
            /* Assumption pending Ra266 verification in all eight octants. */
            bool step = error >= 0;
            if (!(flags & 0x400) || step) x += dx;
            if ((flags & 0x400) || step) y += dy;
            error += step ? (i16)sx : (i16)sy;
        }
    }
    return 0;
}

int ge_fake_read(void *ctx, enum trident_space space, u32 off, u32 *value)
{
    if (space == TRI_SPACE_LFB) {
        if (ge_reads < 16) ge_offsets[ge_reads] = off;
        ++ge_reads;
    }
    return trident_fake_io.read32(ctx, space, off, value);
}
