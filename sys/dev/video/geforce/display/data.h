/* Pure display data contract: GF_FEAT4_DESIGN §2 and G2/N2/N3. */
#ifndef HWDEV_GF_DISPLAY_DATA_H
#define HWDEV_GF_DISPLAY_DATA_H
#include <stdbool.h>
#include "../../../../include/types.h"

#define GF4_TIMINGS 32U
#define GF4_NEG_H 1U
#define GF4_NEG_V 2U
#define GF4_INTERLACE 4U
#define GF4_DBLSCAN 8U
#define GF4_DATA_VERSION 4U
#define GF4_EDID_VERSION 1U
#define GF4_TV_VERSION 1U

enum gf4_rc { GF4_OK=0, GF4_EINVAL=-401, GF4_ERANGE=-402,
 GF4_EFORMAT=-403, GF4_EPLL=-404, GF4_EDDC=-405, GF4_EEDID=-406,
 GF4_ENOSPC=-407, GF4_ESTATE=-408, GF4_ETIME=-409,
 GF4_EUNSUPPORTED=-410, GF4_EBUSY=-411, GF4_ENODEV=-412 };
enum gf4_route_type { GF4_ANALOG=0, GF4_TV=1, GF4_TMDS=2, GF4_LVDS=3 };
struct gf4_timing { u32 khz; u16 hd,hs,he,ht,vd,vs,ve,vt; u32 flags; };
struct gf4_route {
    u8 connector,head,type,or_mask,i2c_index,location;
    u8 head_mask,ext_type; bool dual_link; u32 max_khz,tv_norm;
    u32 clone_mask; /* DCB route indices, zero for a single output */
    u8 clone_outputs;
};
struct gf4_edid_state {
    u32 version,size,ntiming,preferred,extensions,next_block,min_v_hz,max_v_hz;
    u32 min_h_khz,max_h_khz,max_khz;
    bool base_valid,digital,range_valid,truncated; i32 last_rc;
    u32 dtd_seen; /* DTDs seen so far across base+extensions (CEA-861 native rank), PM 2026-11-04 */
    struct gf4_timing timing[GF4_TIMINGS];
};
/* nouveau dispnv04/tvnv17.h:30-51; ctv: disp.h:69, tvmodesnv17.c:406-434. */
struct gf4_tv_state {
    u32 version,size,norm; u8 enc[64];
    u32 hfilter[4][7],hfilter2[4][7],vfilter[4][7],ptv[14],ctv[38];
};
#include "../../../../include/gfx_monitor.h"
#define GF4_RANGE_ROWS 28U
void gf4_range_modes(const struct gfx_monitor_range *,struct gf4_edid_state *);
void gf4_edid_range(const u8 block[128],struct gfx_monitor_range *);
struct gf4_data_ops {
    u32 version,size;
    i32 (*edid_modes)(const u8 block[128],u32 block_no,struct gf4_edid_state *);
    i32 (*tv_state)(u32 norm,const struct gf4_timing *,struct gf4_tv_state *);
    i32 (*tv_modes)(u32 norm,struct gf4_edid_state *);
    void (*edid_range)(const u8 block[128],struct gfx_monitor_range *);
    __typeof__(&gf4_range_modes) range_modes;
};
/* DCB entries remain one route each; head_mask carries all allowed heads.
 * These values own no ROM pointers. */
struct gf4_i2c_port { u8 drive,sense; };
struct gf4_gpio_value { bool present; u8 line,log[2]; };
struct gf4_dcb_values {
    struct gf4_route routes[32]; u32 nroutes;
    struct gf4_i2c_port i2c[16]; i32 i2c_rc[16];
    struct gf4_gpio_value tvdac[2];
};
i32 gf4_edid_modes(const u8 block[128],u32 block_no,struct gf4_edid_state *);
i32 gf4_tv_state_calc(u32 norm,const struct gf4_timing *,struct gf4_tv_state *);
i32 gf4_tv_modes(u32 norm,struct gf4_edid_state *);
i32 gf4_dcb_parse(const u8 *rom,u32 size,u32 bmp_offset,struct gf4_dcb_values *out);
#endif
