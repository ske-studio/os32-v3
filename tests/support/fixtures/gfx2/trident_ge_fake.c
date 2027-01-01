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
    bool pattern = (flags & ~0x1000u) == 0x22;
    u32 base = word(chip, 0x2134) << 6;
    if (pattern && base >= TRI_FAKE_REAL_BYTES) return TRI_E_INVAL;
    bool line = value == 4 && (flags & ~0x700u) == 0xc000;
    u32 mode = word(chip, 0x2122);
    bool keyed = copy && (mode & 0x200);
    if (keyed) mode &= ~0x200;
    u32 cpp = mode == 0x109 ? 2 : 1;
    if ((!line && value != 1) || (cpp == 1 && mode != 0x104) ||
        (!line && !copy && !pattern && flags != 0x4020 && flags != 0x4000)) return TRI_E_INVAL;
    u32 sx = word(chip, 0x213c), sy = word(chip, 0x213e);
    int dx = flags & 0x200 ? -1 : 1, dy = flags & 0x100 ? -1 : 1;
    if (copy) {
        ++ge_copies;
        ge_scan = flags & 0x300;
    } else {
        ++ge_fills;
        ge_solid = flags;
    }
    u32 key = word(chip, 0x2168) & (cpp == 2 ? 0xffff : 0xff);
    u32 fg = word(chip, 0x212c), mix = chip->regs[0x2127];
    /* Ra266 (2026-12-22): the raw 12-bit register is the first error and the
     * chip adds twice the SRC increments. GE_WIDE doubles them once more. */
    int error = (int)(((w - 1) & 0xfff) ^ 0x800) - 0x800;
    int scale = ge_rule == GE_WIDE ? 4 : 2;
    if (ge_rule == GE_TIE) ++error;
    if (line) w = 1;
    for (u32 j = 0; j < h; ++j) {
        for (u32 i = 0; i < w; ++i) {
            u32 col = x+i*dx, row = line ? y : y+j*dy;
            if (col >= 1024 || row >= TRI_FAKE_REAL_BYTES/(1024*cpp)) return TRI_E_INVAL;
            u8 *dst = chip->vram + (row*1024 + col)*cpp;
            if (pattern) {
                u32 rows;
                __builtin_memcpy(&rows, chip->vram + base + (row & 4), 4);
                bool ink = rows & (0x80u << (8 * (row & 3)) >> (col & 7));
                if (!ink && (flags & 0x1000)) continue;
                fg = word(chip, ink ? 0x212c : 0x2130);
            } else if (copy) {
                col = sx+i*dx; row = sy+j*dy;
                if (col >= 1024 || row >= TRI_FAKE_REAL_BYTES/(1024*cpp)) return TRI_E_INVAL;
                u8 *src = chip->vram + (row*1024 + col)*cpp;
                fg = src[0] | (cpp == 2 ? src[1] << 8 : 0);
                if (keyed && fg == key) continue;
            }
            u32 out = 0, old = dst[0] | (cpp == 2 ? dst[1] << 8 : 0);
            for (int bit = 0; bit < 8*cpp; ++bit) {
                int index = ((fg >> bit) & 1)*(copy ? 2 : 4) + ((old >> bit) & 1);
                out |= ((mix >> index) & 1) << bit;
            }
            dst[0] = out;
            if (cpp == 2) dst[1] = out >> 8;
        }
        if (line) {
            bool step = error >= 0;
            if (!(flags & 0x400) || step) x += dx;
            if ((flags & 0x400) || step) y += dy;
            error += scale * (step ? (i16)sx : (i16)sy);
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
