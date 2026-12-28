/* hal-emu (NP21/W ba53bdb): NP21/W の仮想画面装置の契約と、起動の時に呼ぶ口。 */
#ifndef OS32_HAL_EMU_H
#define OS32_HAL_EMU_H
#include "gfx_hal.h"
#include "os32_gfx2_video.h"

/* 32 bit の IN / OUT だけ。命令は OUT が戻った時に終わっている。 */
#define HE_PORT   0xFAC0u   /* IN = HE_ID、OUT = 命令の物理番地 */
#define HE_STATUS 0xFAC4u
#define HE_CAPS   0xFAD0u
#define HE_ID     0x314C4148u
#define HE_VBLANK 0xFAC8u
#define HE_PENDING 0xFAD4u
#define HE_CAP_NEED (1u | 2u | 4u | 64u | 256u | 512u | 0x800u | 0x1000u | 0x2000u)
#define HE_VRAM_MAX (64u * 1024 * 1024)
#define HE_WORK 65536u
#define HE_ALIGN 64u
#define HE_DEPTH_MAX 32u

enum { HE_OK, HE_INVALID, HE_ADDRESS, HE_UNSUPPORTED, HE_BUSY, HE_IO };
enum { HE_FILL = 1, HE_COPY = 2, HE_STRETCH = 3, HE_MONO = 4, HE_ROP4 = 7,
       HE_ALPHA = 8, HE_PATTERN = 10, HE_MODE = 16, HE_FLIP = 17, HE_SET_PALETTE = 18,
       HE_GAMMA = 19, HE_DPMS = 23, HE_DISABLE = 24, HE_MPEG_BLOCK = 35,
       HE_DEPTH_CREATE = 37, HE_DEPTH_FREE = 38, HE_SCENE2 = 39, HE_COPY_INDEX8 = 40 };
enum { HE_KEY = 1, HE_TRANSPARENT = 16, HE_ROP = 32, HE_CENTER = 0x40, HE_PALETTE = 0x80 };
#define HE_INDEX8 1u

struct he_cmd {
    u32 magic, op, flags, fmt;
    u32 dst, dp, w, h;
    u32 src, sp, sw, sh;
    u32 fg, bg, aux, arg;
};
STATIC_ASSERT(sizeof(struct he_cmd) == 64, he_cmd_layout);

/* HE_MPEG_BLOCK の係数より前の部分 (halemu/abi.h)。 */
#define HE_VIDEO_VERSION 1u
#define HE_MB_MAX 2032u
struct he_plane { u32 addr, pitch, bytes; };
struct he_nv12 { struct he_plane y, uv; };
struct he_tap { u32 ref, parity; int dx, dy; };
struct he_mpeg_block {
    u32 version, bytes, width, height;
    struct he_nv12 dst, src[2];
    u32 mbx, mby, picture, dct, pred, stage, cbp;
    struct he_tap tap[2][2];
};
STATIC_ASSERT(sizeof(struct he_mpeg_block) == 180, he_mpeg_layout);

/* SCENE2 (halemu/abi.h)。bytes は頭を含む。 */
#define HE_LEVEL_MAX 13u
enum { HE_KEEP_COLOR = 1, HE_DRAW = 32, HE_STATE = 33, HE_TEXTURE = 35, HE_TRANSFORM = 36, HE_DRAW_TL = 37, HE_CLEAR = 39 };
enum { HE_ZTEST = 1, HE_ZWRITE = 2, HE_BLEND = 4, HE_CULL_CW = 16, HE_CULL_CCW = 32,
       HE_WIRE = 64, HE_ALPHA_TEST = 512, HE_STENCIL = 1024, HE_SPECULAR = 2048 };
struct he_scene2 { u32 version, bytes; };
struct he_record { u32 op, bytes; };
struct he_rect { u32 left, top, right, bottom; };
struct he_state {
    struct he_record h;
    u32 flags, zfunc, afunc, aref;
    u32 src_rgb, dst_rgb, src_a, dst_a, eq_rgb, eq_a, color, mask_off;
    u32 func, ref, mask, wmask, fail, zfail, zpass;
};
struct he_level { u32 addr, pitch; };
struct he_texture {
    struct he_record h;
    u32 fmt, width, height, levels, generation;
    u32 wrap_s, wrap_t, min_filter, mag_filter, mip;
    struct he_level level[];
};
struct he_draw2 {
    struct he_record h;
    u32 prim, vertices, count, indices, index_count;
    struct he_rect clip;
};
struct he_transform {
    struct he_record h;
    int vx, vy;
    u32 vw, vh, nlight, power, reserved[2];
};
struct he_draw_tl {
    struct he_draw2 draw;
    u32 stride;
};
STATIC_ASSERT(sizeof(struct he_transform) == 40 && sizeof(struct he_draw_tl) == 48, he_tl_layout);
struct he_clear {
    struct he_record h;
    u32 mask, color, depth, stencil;
    struct he_rect rect;
};
STATIC_ASSERT(sizeof(struct he_scene2) == 8 && sizeof(struct he_state) == 84 &&
              sizeof(struct he_texture) == 48 && sizeof(struct he_level) == 8 &&
              sizeof(struct he_draw2) == 44 && sizeof(struct he_clear) == 40, he_scene_layout);

extern GfxBackend gfx_backend_hal_emu __attribute__((weak));
int hal_emu_detect(void) __attribute__((weak));        /* 1 = 有る。画面は変えない */
int hal_emu_boot_reserve(void) __attribute__((weak));  /* 1 = 面を用意した */
extern u32 he_vram, he_heap_bytes;
static inline u32 he_work_pa(void) { return he_vram + he_heap_bytes; }
/* 256 色を作業域に置いて番地を返す。COPY_INDEX8 の aux に使う。表は装置が作る。 */
u32 he_palette_pa(const u32 *pal);
u32 he_send_raw(struct he_cmd c);
int he_send(struct he_cmd c);
struct gfx2_rect;
extern const struct GfxBackendV2 hal_emu_v2;
struct gfx2_exec;
struct gfx2_surf;
struct gfx2_ext_ref;
extern const struct layer_io he_layers;
int he_video_check(const struct gfx2_exec *ex);
int he_video_emit(const struct gfx2_exec *ex);
int he_video_decode(void *ctx, const GFX2_VideoDecode *cmd, const struct gfx2_ext_ref *ref);
int he_2d_check(const struct gfx2_exec *ex);
int he_2d_emit(const struct gfx2_exec *ex);
u32 he_2d_caps(void);
void he_3d_caps(GFX2_Caps *out);
int he_3d_check(const struct gfx2_exec *ex);
int he_3d_emit(const struct gfx2_exec *ex);
int he_mpeg_check(const struct gfx2_exec *ex);
int he_mpeg_emit(const struct gfx2_exec *ex);
u32 he_surf_pa(const struct gfx2_surf *s);
int he_set_front(u32 pa, u32 pitch, u32 w, u32 h, u32 fmt);
int he_present(const struct gfx2_surf *s, const struct gfx2_rect *r);
int he_front_row(int x, int y, u32 n, const void *in);
int he_palette(void *ctx, u32 first, u32 count, const u32 *rgb);
#endif
