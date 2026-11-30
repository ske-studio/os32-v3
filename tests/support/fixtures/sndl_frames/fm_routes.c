#include "lib/os32_opna/opna.h"
#include "../fm_control/check.h"

static unsigned char state[2][OPNA_STATE_BYTES] __attribute__((aligned(OPNA_STATE_ALIGN)));
static unsigned char ram[2][OPNA_ADPCM_BYTES];

void synth_panic(void)
{
    check(0, "FM route panic\n");
    __builtin_unreachable();
}

static void reg(unsigned address, unsigned value)
{
    for (unsigned chip = 0; chip < 2; ++chip)
        check(!opna_write(state[chip], address, value), "FM register write\n");
}

static void compare(unsigned n)
{
    unsigned char block[4 * OPNA_MAX_FRAMES], single[4];
    unsigned pos = 0, edge;
    while (pos < n) {
        unsigned used = opna_render_span(state[0], block, n - pos, 1, 0, &edge);
        check(used && used <= n - pos, "FM interval length\n");
        for (unsigned i = 0; i < used; ++i) {
            check(opna_render_span(state[1], single, 1, 1, 0, &edge) == 1, "FM sample length\n");
            for (unsigned j = 0; j < 4; ++j)
                check(block[4*i+j] == single[j], "FM route PCM mismatch\n");
        }
        pos += used;
    }
}

void _start(void)
{
    for (unsigned chip = 0; chip < 2; ++chip)
        check(!opna_init(state[chip], OPNA_STATE_BYTES, ram[chip], OPNA_ADPCM_BYTES), "FM init\n");
    for (unsigned slot = 0; slot < 4; ++slot) {
        reg(0x30 + slot*4, slot+1);
        reg(0x40 + slot*4, slot*4);
        reg(0x50 + slot*4, 30-slot);
        reg(0x60 + slot*4, 0x98);
        reg(0x80 + slot*4, 0x3f);
    }
    reg(0xa4, 0x22);
    reg(0xa0, 0x91);
    reg(0xb4, 0xf7);
    for (unsigned algo = 0; algo < 8; ++algo) {
        for (unsigned fb = 0; fb < 8; ++fb) {
            reg(0xb0, algo | (fb << 3));
            reg(0x28, 0xf0);
            for (unsigned lfo = 0; lfo < 2; ++lfo) {
                reg(0x22, lfo ? 15 : 0);
                compare(251);
            }
            reg(0x28, 0);
            compare(37);
        }
    }
    passed();
}
