#include "media_int.h"
#include <stddef.h>
#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"

#include "mpv_vlc.h"

const MpvNode *mpv_plm_tree(int id)
{
    _Static_assert(sizeof(MpvNode) == sizeof(plm_vlc_t) &&
                   sizeof(MpvNode) == sizeof(plm_vlc_uint_t), "PLM node");
    static const void *const tree[] = {
        PLM_VIDEO_MACROBLOCK_ADDRESS_INCREMENT, PLM_VIDEO_MACROBLOCK_TYPE_INTRA,
        PLM_VIDEO_MACROBLOCK_TYPE_PREDICTIVE, PLM_VIDEO_MACROBLOCK_TYPE_B,
        PLM_VIDEO_CODE_BLOCK_PATTERN, PLM_VIDEO_MOTION, PLM_VIDEO_DCT_COEFF,
        NULL, PLM_VIDEO_ZIG_ZAG, PLM_VIDEO_INTRA_QUANT_MATRIX
    };
    return tree[id];
}
