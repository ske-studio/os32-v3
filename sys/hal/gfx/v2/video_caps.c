#include <stdbool.h>
#include "video.h"
#include "extended.h"
#include "lib/gfx2_video.h"

/* Execution stages add one bit per connected operation. */
#define VIDEO_EXEC_OPS ((1u << GFX2_VIDEO_OP_UPLOAD) | (1u << GFX2_VIDEO_OP_CONVERT) | (1u << GFX2_VIDEO_OP_BLIT))

static void add_caps(struct gfx2_adapter *a, u32 op, u32 f, u32 k, u32 code, GFX2_ExtCaps *out)
{
    const struct gfx2_video_hw_ops *hw = a->v1->video_hw;
    u32 available = (VIDEO_EXEC_OPS >> op) & 1u;
    out->hw |= hw ? hw->query(a->ctx, a->v1->video_pci_id, code) : 0;
    out->now_sw |= available;
    out->exact |= available;
    if (op == GFX2_VIDEO_OP_UPLOAD) return;

    u32 size = k == GFX2_VIDEO_FILTER_BICUBIC ? 128 : 64;
    GFX2_VideoBlit b = {.h = {GFX2_EXT_VIDEO_BLIT, sizeof(b)}, .op = op,
        .f = {.fmt = f, .w = 64, .h = 64}, .filter = k,
        .src = {0, 0, 64, 64}, .target = {0, 0, size, size},
        .correct = !!(code & GFX2_VIDEO_CAP_CORRECT)};
    if (b.correct) b.matrix[0] = b.matrix[5] = b.matrix[10] = 256;
    struct gfx2_video_plane cell[3];
    u32 n = gfx2_video_planes(f, 64, 64, cell);
    struct gfx2_surf surf[4];
    struct gfx2_ext_ref ref[4];
    for (u32 i = 0; i < n; i++) {
        gfx2_probe_surf(a, cell[i].fmt, cell[i].w, cell[i].h, &surf[i]);
        ref[i] = (struct gfx2_ext_ref){.s = &surf[i], .access = GFX2_CPU_R};
        b.f.p[i].sid = i + 1;
    }
    gfx2_probe_surf(a, GFX2_FMT_XRGB8888, size, size, &surf[n]);
    ref[n] = (struct gfx2_ext_ref){.s = &surf[n], .access = GFX2_CPU_W};
    b.dst.sid = n + 1;
    u32 how;
    if (!gfx2_ext_single(a, &b.h, ref, n + 1, NULL, 1, &how) && how == GFX2_HOW_HW)
        out->hw = out->now_hw = 1;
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
                if (basic || code == detail) add_caps(a, op, f, k, detail, out);
                if (code == detail) return 0;
                if (op == GFX2_VIDEO_OP_UPLOAD) continue;
                detail += GFX2_VIDEO_CAP_CORRECT;
                if (basic || code == detail) add_caps(a, op, f, k, detail, out);
                if (code == detail) return 0;
            }
        }
    }
    return upload || blit ? 0 : OS32_ERR_INVAL;
}
