#ifndef GFX_OSRI_VIEW_H
#define GFX_OSRI_VIEW_H
#include "osri_view_contract.h"
/* Kernel-owned call context. No USER pointers survive the entry copy. */
struct OsriViewRun { int caller; u32 start, duration_ms; };
int gfx_is_started(void);
int gfx_osri_poll_abort(int caller);
struct gfx_kernel_fb;
struct OsriImage;
/* Convert into a borrowed PACKED8 rectangle without presenting it. */
int gfx_osri_bake_pixels(const char *path, struct gfx_kernel_fb *client,
                         struct OsriImage *image);
#endif
