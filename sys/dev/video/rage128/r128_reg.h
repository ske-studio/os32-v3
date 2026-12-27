/*
 * Copyright 1999, 2000 ATI Technologies Inc., Markham, Ontario,
 *                      Precision Insight, Inc., Cedar Park, Texas, and
 *                      VA Linux Systems Inc., Fremont, California.
 *
 * All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation on the rights to use, copy, modify, merge,
 * publish, distribute, sublicense, and/or sell copies of the Software,
 * and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice (including the
 * next paragraph) shall be included in all copies or substantial
 * portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NON-INFRINGEMENT.  IN NO EVENT SHALL ATI, PRECISION INSIGHT, VA LINUX
 * SYSTEMS AND/OR THEIR SUPPLIERS BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */
/* X.Org xf86-video-r128 524f48c4f7c8, src/r128_reg.h.
 * Read list per RAGE128_DRV_DESIGN §5.4. */
#ifndef R128_REG_H
#define R128_REG_H
#define GEN_RESET_CNTL 0x00f0
#define SRC_PITCH_OFFSET 0x1428
#define DST_PITCH_OFFSET 0x142c
#define DP_GUI_MASTER_CNTL 0x146c
#define DP_BRUSH_FRGD_CLR 0x147c
#define SRC_X_Y 0x1590
#define DST_X_Y 0x1594
#define DST_WIDTH_HEIGHT 0x1598
#define CLR_CMP_CLR_SRC 0x15c4
#define CLR_CMP_MASK 0x15cc
#define DP_SRC_FRGD_CLR 0x15d8
#define DP_SRC_BKGD_CLR 0x15dc
#define GUI_SCRATCH_REG0 0x15e0
#define DP_CNTL 0x16c0
#define DEFAULT_SC_BOTTOM_RIGHT 0x16e8
#define GUI_STAT 0x1740
#define HOST_DATA0 0x17c0
#define GPIO_MONID       0x0068
#define CLOCK_CNTL_INDEX 0x0008
#define CLOCK_CNTL_DATA  0x000c
#define PALETTE_INDEX    0x00b0
#define PALETTE_DATA     0x00b4
#define CRTC_VLINE       0x0210
#define CRTC_GEN_CNTL    0x0050
#define CRTC_EXT_CNTL    0x0054
#define CONFIG_CNTL      0x00e0
#define CONFIG_MEMSIZE   0x00f8
#define PC_NGUI_CTLSTAT  0x0184
#define CRTC_OFFSET      0x0224
#define CRTC_OFFSET_CNTL 0x0228
#define CRTC_PITCH       0x022c
#define OVR_CLR          0x0230
#define CUR_OFFSET       0x0260
#define CUR_HORZ_VERT_POSN 0x0264
#define CUR_HORZ_VERT_OFF 0x0268
#define CUR_CLR0         0x026c
#define CUR_CLR1         0x0270
#define CLR_CMP_CNTL     0x15c0
#define AUX_SC_CNTL      0x1660
#define DP_DATATYPE      0x16c4
#define DP_WRITE_MASK    0x16cc
#define SC_TOP_LEFT      0x16ec
#define SC_BOTTOM_RIGHT  0x16f0
#define SCALE_3D_CNTL    0x1a00
#define DAC_CNTL         0x0058
#define MEM_CNTL         0x0140
#define H_TOTAL_DISP     0x0200
#define H_SYNC           0x0204
#define V_TOTAL_DISP     0x0208
#define V_SYNC           0x020c
#define DDA_CONFIG       0x02e0
#define DDA_ON_OFF       0x02e4

static const u16 registers[] = {
    0x0050, 0x0054, DAC_CNTL, 0x005c, 0x0068, 0x00e0, 0x00f8, 0x0100,
    0x0104, 0x0108, MEM_CNTL, H_TOTAL_DISP, H_SYNC, V_TOTAL_DISP, V_SYNC,
    CRTC_VLINE, 0x0224, 0x0228, 0x022c, 0x0230, 0x0284, DDA_CONFIG, DDA_ON_OFF, 0x0420,
    0x0030, 0x0170, 0x0174, 0x017c, 0x0184, 0x0704, 0x0710, 0x0714, 0x07b8,
    0x07fc, 0x0a18, 0x16c4, 0x1740, 0x1a00, 0x0040, 0x0044,
    0x0300, 0x0304, 0x0308, 0x030c, 0x0324, 0x0328, 0x032c, 0x03e0,
    0x03e4, 0x03f8, 0x03fc
};
static const u8 pll_indices[] = {
    2, 3, 4, 5, 6, 7, 8, 9, 0x0a, 0x0d, 0x0f, 0x2a, 0x2b, 0x2c, 0x2d
};
#endif
