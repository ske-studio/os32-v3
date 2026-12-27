#ifndef GFX2_EXTENDED_H
#define GFX2_EXTENDED_H
#include "redir_access.h"
#include "os32_gfx2.h"

struct gfx2_ext_caller { struct caller_access access; };
struct gfx2_adapter;
typedef int (*gfx2_ext_command)(const struct gfx2_ext_caller *, struct gfx2_adapter *,
                                const GFX2_ExtHeader *);
typedef int (*gfx2_ext_query)(const struct gfx2_ext_caller *, struct gfx2_adapter *,
                              u32, GFX2_ExtCaps *);
int gfx2_ext_2d(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *);
int gfx2_extended_for(const struct gfx2_ext_caller *, u32, u32, const GFX2_ExtHeader *);
int gfx2_ext_caps_for(const struct gfx2_ext_caller *, u32, u32, u32, GFX2_ExtCaps *);

struct gfx2_ext;
struct gfx2_ext_ref;
struct gfx2_rect;
struct gfx2_surf;
void gfx2_probe_surf(const struct gfx2_adapter *, u32 fmt, u32 w, u32 h, struct gfx2_surf *out);
int gfx2_ext_list_prepare(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *cmd, struct gfx2_ext *out);
int gfx2_ext_list(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *cmd);
int gfx2_ext_single(struct gfx2_adapter *, const GFX2_ExtHeader *rec, const struct gfx2_ext_ref *ref, u32 nref, const struct gfx2_rect *clip, int check, u32 *how);
int gfx2_ext_prop(const struct gfx2_ext_caller *, struct gfx2_adapter *, const GFX2_ExtHeader *);
int gfx2_ext_list_mpeg(struct gfx2_adapter *, GFX2_ExtHeader *rec, u32 left, struct gfx2_ext_ref *ref, u32 *nref);

#endif
