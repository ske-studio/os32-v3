#include "pc98.h"
#include "platform_display.h"
#include "io.h"
#include "../../dev/video/kcg/kcg.h"
#include "gaiji_glyphs.inc"

static void gaiji_out(u16 port, u8 value)
{
    outp(port, value);
    io_wait();
}

/* PC9800Bible §2-6-5. V86 ゲストが書き換えた外字もここで戻す。 */
void platform_display_kcg_code(void)
{
    gaiji_out(MODE_FF1_PORT, MFF1_KCG_BITMAP);
    for (int i = 0; i < 35; i++) {
        gaiji_out(KCG_CODE_LO, 0x21 + i);
        gaiji_out(KCG_CODE_HI, 0x76 - TVRAM_JIS_HI_BIAS);
        for (int row = 0; row < 16; row++) {
            gaiji_out(KCG_LINE_SEL, row | KCG_LINE_LEFT);
            gaiji_out(KCG_DATA, gaiji_glyphs[i][2 * row]);
            gaiji_out(KCG_LINE_SEL, row);
            gaiji_out(KCG_DATA, gaiji_glyphs[i][2 * row + 1]);
        }
    }
    gaiji_out(MODE_FF1_PORT, MFF1_KCG_CODE);
}
