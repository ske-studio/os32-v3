#ifndef R128_SEND_H
#define R128_SEND_H
#include "r128.h"

struct gfx2_ext;
struct gfx2_3d_state;

struct r128_sender {
    int (*start)(void);                          /* 0、NOSYS = この送り方は使えない */
    int (*send)(const u32 *words, u32 n);        /* CCE の包みの語の並び */
    void (*kick)(void);
    int (*idle)(u32 dl_us);                      /* 描画の回路が空くまで */
    int (*halt)(void);                           /* この送り方を止める */
    int (*hostdata)(const struct gfx2_exec *ex); /* HOSTDATA の命令 1 つ */
};
extern const struct r128_sender r128_mmio, r128_cce, r128_ring;

int r128_send_start(void);
int r128_send(const u32 *words, u32 n);
int r128_kick(void);
int r128_idle(u32 dl_us);
int r128_send_stop(void);
int r128_hostdata(const struct gfx2_exec *ex);

int r128_mmio_start(void);
int r128_mmio_send(const u32 *words, u32 n);
int r128_mmio_idle(u32 dl_us);
int r128_mmio_halt(void);
int r128_mmio_hostdata(const struct gfx2_exec *ex);

int r128_upload_begin(const struct gfx2_exec *ex, u8 **dst);
int r128_upload_data(const struct gfx2_exec *ex, u8 *dst);
int r128_2d_check(const struct gfx2_exec *ex);
int r128_2d_emit(const struct gfx2_exec *ex);
int r128_2d_readback(const struct gfx2_exec *ex, u8 *kbuf);
void r128_2d_defaults(void);
int r128_engine_reset(void);
void r128_2d_caps(GFX2_Caps *out);
int r128_fence_emit(u32 v2, u32 dl_us);
int r128_fence_state(u32 *completed, u32 *failed_upto);
int r128_fence_wait(u32 v2, u32 dl_us);
int r128_heap_range(u32 *base, u32 *size, u32 *phys);
int r128_surf_alloc(struct gfx2_surf *s);
int r128_surf_kva(const struct gfx2_surf *s, u8 **va);

void r128_cce_microcode(void);
int r128_cce_start(void);
int r128_cce_send(const u32 *words, u32 n);
int r128_cce_idle(u32 dl_us);
int r128_cce_halt(void);
int r128_cce_hostdata(const struct gfx2_exec *ex);

void r128_ring_kick(void);
int r128_ring_color(const u32 *header, u32 n, const u8 *src, u32 pitch, u32 stride, u32 rows);
int r128_ring_start(void);
int r128_ring_send(const u32 *words, u32 n);
int r128_ring_halt(void);
int r128_ring_idle(u32 dl_us);
int r128_gart_bind(void *ctx, const u32 *pfn, u32 n, u32 *gpu_off);
int r128_gart_unbind(void *ctx, u32 gpu_off, u32 n);

int r128_scale_check(const struct gfx2_exec *ex);
int r128_scale_emit(const struct gfx2_exec *ex);
int r128_scale_ext_check(const struct gfx2_exec *x);
int r128_scale_ext_emit(const struct gfx2_exec *x);
void r128_engine_use(u32 what);
void r128_scale_caps(GFX2_Caps *out);

int r128_3d_layout(void *ctx, const struct gfx2_surf *s, struct gfx2_surf_layout *out);
int r128_3d_check(void *ctx, const struct gfx2_ext *x);
int r128_3d_emit(void *ctx, const struct gfx2_ext *x);

int r128_3d_draw_check(const struct gfx2_ext *x, const struct gfx2_3d_state *st, const GFX2_3dDraw *draw);
int r128_3d_draw(const struct gfx2_ext *x, const struct gfx2_3d_state *st, const GFX2_3dDraw *draw);

int r128_3d_tex_layout(const struct gfx2_surf *s, struct gfx2_surf_layout *out);
int r128_3d_tex_check(const struct gfx2_ext *x, const struct gfx2_3d_state *st, u32 unit);
int r128_3d_tex(const struct gfx2_ext *x, const struct gfx2_3d_state *st, u32 unit);
void r128_3d_caps(GFX2_Caps *out);

int r128_3d_state_check(const struct gfx2_ext *x, const struct gfx2_3d_state *st);
int r128_3d_state(const struct gfx2_ext *x, const struct gfx2_3d_state *st);

#define R128_WORK_BASE 0x240000u
#define R128_WORK_BYTES 0x40000u
u32 r128_work_base(void);
#define R128_WAIT_US 100000u

extern u32 r128_words[4097], r128_role;
u32 r128_send_kind(void);
u32 r128_card_addr(const struct gfx2_surf *s);
void r128_sender_reset(void);
void r128_engine_pulse(void);
bool r128_expired(u32 start, u32 limit);
int r128_flush(u32 start, u32 limit);
u32 r128_datatype(u32 fmt);

static inline void r128_pkt0(u32 *out, u32 reg, u32 n)
{
    *out = ((n - 1) << 16) | (reg >> 2);
}

static inline void r128_pkt0_same(u32 *out, u32 reg, u32 n)
{
    r128_pkt0(out, reg, n);
    *out |= 0x8000;
}

static inline void r128_pkt3(u32 *out, u32 op, u32 n)
{
    *out = 0xc0000000 | ((n - 1) << 16) | op;
}

static inline void r128_put(u32 **p, u32 reg, u32 value)
{
    r128_pkt0((*p)++, reg, 1);
    *(*p)++ = value;
}

static inline u32 r128_xy(u32 x, u32 y)
{
    return (x << 16) | (y & 0xffff);
}

static inline u32 r128_cpp(u32 fmt)
{
    u32 type = r128_datatype(fmt);
    return type == 2 ? 1 : type == 6 ? 4 : 2;
}

static inline u32 r128_pitch_offset(const struct gfx2_surf *s)
{
    return ((s->pitch / r128_cpp(s->fmt) / 8) << 21) | (r128_card_addr(s) >> 5);
}
#endif
