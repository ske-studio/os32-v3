#ifndef GFX2_V2_VIDEO_H
#define GFX2_V2_VIDEO_H

#include "gfx2_int.h"
#include "redir_access.h"
#include "os32_gfx2_video.h"

struct gfx2_ext_caller;
struct gfx2_video_hw_ops { u32 (*query)(void *ctx, u32 pci_id, u32 code); };
int gfx2_video_caps(const struct gfx2_ext_caller *, struct gfx2_adapter *, u32, GFX2_ExtCaps *);

#define GFX2_VIDEO_DL_US 1000000u
#define GFX2_VIDEO_BAND 64

union video_cmd {
    GFX2_VideoUpload upload;
    GFX2_VideoBlit blit;
};
enum video_path { VIDEO_NONE, VIDEO_KVA, VIDEO_AS_MAP, VIDEO_DRAW_ROWS };
struct video_request {
    struct caller_access caller;
    u32 a, ag, code;
    union video_cmd cmd;
};
struct video_view {
    struct gfx2_surf *s;
    u32 row_bytes, rows, pitch;
    enum video_path path;
};
struct video_plan {
    struct video_view plane[3], dst;
    u32 n, how;
    GXRect clip;
    struct gfx2_binding *binding;
    u32 dst_fmt;
    const u32 *pal;
    u32 colors;
};

struct video_read_view {
    u32 fmt, w, h, n;
    struct video_view live[3];
    const u8 *snapshot[3];
    u32 pitch[3];
    u32 alloc_owner, pfn, npages;
};

int gfx2_ext_video_upload(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *);
int gfx2_ext_video_blit(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *);
int video_upload(const struct video_request *, const struct video_plan *);
int video_blit_hw(const struct video_request *, const struct video_plan *, int check, u32 *how);
int video_blit(const struct video_request *, struct video_plan *);
int video_plan(const struct video_request *req, struct video_plan *out);
int video_plan_input(u32 a, u32 ag, const struct caller_access *caller,
                     const GFX2_VideoFrame *f, struct video_plan *out);
int video_begin(struct gfx2_surf *s, u32 access);
int video_bytes(const struct caller_access *caller, const struct video_view *v,
                u32 write, u32 row, u32 off, u8 *buf, u32 len);

int video_snapshot(u32 a, u32 ag, const struct caller_access *caller,
                   const GFX2_VideoFrame *f, u32 layer_owner, struct video_read_view *out);
int video_snapshot_fill(const struct video_plan *p, const GFX2_VideoFrame *f,
                        u32 layer_owner, struct video_read_view *out);
int video_drop_snapshot(struct video_read_view *v);
int video_sample_row(const struct caller_access *caller, const struct video_read_view *src,
                     const GFX2_VideoBlit *b, i32 x, i32 y, u32 count, u32 *argb);

int video_snapshot_check(const struct video_plan *p);
int video_snapshot_frames(struct video_read_view *v);

#endif
