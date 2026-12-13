#include <stdbool.h>
#include "video.h"

/* Execution stages add one bit per connected operation. */
#define VIDEO_EXEC_OPS ((1u << GFX2_VIDEO_OP_UPLOAD) | (1u << GFX2_VIDEO_OP_CONVERT) | (1u << GFX2_VIDEO_OP_BLIT))

static void add_caps(struct gfx2_adapter *a, u32 op, u32 code, GFX2_ExtCaps *out)
{
    const struct gfx2_video_hw_ops *hw = a->v1->video_hw;
    u32 available = (VIDEO_EXEC_OPS >> op) & 1u;
    out->hw |= hw ? hw->query(a->ctx, a->v1->video_pci_id, code) : 0;
    out->now_sw |= available;
    out->exact |= available;
}

int gfx2_video_caps(const struct gfx2_ext_caller *caller, struct gfx2_adapter *a,
                    u32 code, GFX2_ExtCaps *out)
{
    (void)caller;
    bool upload = code == GFX2_EXT_VIDEO_UPLOAD;
    bool blit = code == GFX2_EXT_VIDEO_BLIT;
    *out = (GFX2_ExtCaps){0};
    for (u32 op = GFX2_VIDEO_OP_UPLOAD; op <= GFX2_VIDEO_OP_BLIT; ++op) {
        bool basic = op == GFX2_VIDEO_OP_UPLOAD ? upload : blit;
        u32 last = op == GFX2_VIDEO_OP_BLIT ? GFX2_VIDEO_FILTER_BICUBIC : 0;
        for (u32 f = GFX2_VIDEO_FMT_YUY2; f <= GFX2_VIDEO_FMT_NV12; ++f) {
            for (u32 k = last ? GFX2_VIDEO_FILTER_NEAREST : 0; k <= last; ++k) {
                u32 detail = GFX2_VIDEO_CAP(op, f, k);
                if (basic || code == detail) add_caps(a, op, detail, out);
                if (code == detail) return 0;
                if (op == GFX2_VIDEO_OP_UPLOAD) continue;
                detail += GFX2_VIDEO_CAP_CORRECT;
                if (basic || code == detail) add_caps(a, op, detail, out);
                if (code == detail) return 0;
            }
        }
    }
    return upload || blit ? 0 : OS32_ERR_INVAL;
}
