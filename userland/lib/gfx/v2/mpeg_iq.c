#include "mpeg_int.h"

/* LEVEL only. Intra DC is already reconstructed. */
void mpeg_iq(const GFX2_MpegMacroblock *cmd, unsigned b, const short *level, short out[64])
{
    int intra = cmd->pred == GFX2_MPEG_PRED_INTRA;
    int scale = cmd->scale;
    int sum = 0;
    for (int i = 0; i < 64; ++i) {
        int q = level[i];
        int value = q;
        if (q && (!intra || i != 0)) {
            int level = 2 * q;
            if (!intra) level += (q > 0) - (q < 0);
            value = level * cmd->matrix[b >= 4][i] * scale / 32;
        }
        out[i] = value < -2048 ? -2048 : value > 2047 ? 2047 : value;
        sum += out[i];
    }
    if (sum % 2 == 0) out[63] ^= 1;
}
