#define GFX2_PC98_DEFINE_BASE
#include "gfx2_pc98_base.inc"

void _start(void)
{
    static const u8 expected[16][3] = {
        {0,0,0}, {0,0,7}, {7,0,0}, {7,0,7}, {0,7,0}, {0,7,7}, {7,7,0}, {7,7,7},
        {0,0,0}, {0,0,15}, {15,0,0}, {15,0,15}, {0,15,0}, {0,15,15}, {15,15,0}, {15,15,15}
    };
    u32 adapter, gen;
    pc98_base_init();
    /* An unwritten component, including black, must fail the comparison. */
    kmemset(dac, 0xff, sizeof(dac));
    if (gfx_enter_for(owner, 1, &adapter, &gen)) pc98_host_exit(1);
    for (unsigned i = 0; i < 16; ++i)
        for (unsigned c = 0; c < 3; ++c)
            if (dac[i][c] != expected[i][c]) pc98_host_exit(2);
    if (!scroll_retrace_seen) pc98_host_exit(4);
    pc98_host_exit(0);
}
