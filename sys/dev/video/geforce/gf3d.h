/* GeForce gf3d declarations. */
#ifndef GF3D_H
#define GF3D_H
#include "accel.h"
#include "vram_view.h"
#include "os32_gfx2_3d.h"

struct gf_v2;
struct gfx2_ext;
struct gfx2_exec;
struct gfx2_surf;
struct gfx2_surf_layout;
struct gfx2_3d_state;
struct gf3d_need { u32 words, frags; };

#define GF3D_SUBC 7U
#define GF3D_RES_BYTES 0x101000U
#define GF3D_FRAG_BYTES 1024U             /* 1 枠 = 256 語 */
#define GF3D_FRAG_SLOTS 1002U             /* 固定の fragment の輪 */
#define GF3D_FRAG_PAL 1020U               /* INDEX8 の色の表 */
#define GF3D_FRAG_BLIT 1021U              /* COPY の四角 (G7b) */
#define GF3D_FRAG_BICUBIC 1022U           /* bicubic の表、2 枠 (G9b) */
#define GF3D_FRAG_LIST_MAX 546U           /* 1 束の DRAW の上限 (64 KiB ÷ 120 B) */
#define GF3D_FENCE_OFF 0x100000U
#define GF3D_VP_FIXED 496U                /* 固定の頂点プログラムの番地 (命令の番号) */
#define GF3D_GROUP_WORDS 512U             /* DRAW 1 つの前に積む状態の語の上限 */
#define GF3D_DEFAULT_WORDS 256U           /* gf3d_defaults の語の上限。予約の大きさだけに使う */
enum { GF3D_OBJ_SWZSURF, GF3D_OBJ_CURIE, GF3D_OBJ_FENCE, GF3D_OBJ_QUERY, GF3D_OBJ_COUNT };
#define GF3D_HANDLE(i) (GF3_HANDLE_GART_DMA + 1U + (i))   /* i = 4・5 は PMPEG の object と DMA (G10a) */

/* SIFM limits shared by the scale plan and COPY (§4.8). */
enum { SCALE_TILE = 1024, SIFM_ALIGN = 64, SIFM_MAX = 2047 };

struct gf3d_frag_cursor {
    u32 at, slot, key[8];
    bool have;
};

struct gf3d {
    struct gf2_object obj[GF3D_OBJ_COUNT];
    struct gf_vram_reservation_node node;  /* 常駐。1 回取ったら返さない */
    u32 base;                              /* 予約の先頭。0 = まだ取っていない */
    u32 epoch;                             /* この epoch で gf3d_init を試した */
    u8 ready;                              /* object と初期の語まで済んだ */
    struct gf_inst query;                  /* query の枠 */
    u8 query_kind[32];                     /* 0xff 結果なし、0 隠れの数、1 時刻 (G8) */
    u8 vp_fixed;                           /* 固定の頂点プログラムが 496 番地にある (G3) */
    const GFX2_3dProgram *vp_loaded;       /* 0 番地にある lang 1 の頂点の記録。束の中だけ (G6) */
    struct gf3d_frag_cursor frag;          /* DRAW の輪と最後の鍵 (§4.7) */
    struct gf3d_frag_cursor quad[4];       /* 単色、掛ける、置換、鍵つき (§4.9) */
    const u32 *quad_words;                 /* 直近の動画・マスクの列。NULL は無効 */
    u16 quad_slot;
    u8 pal;
    u8 vdec_fp;                            /* 枠 1002〜1019、3 枠で 1 本 */
    u8 blit_fp, bicubic;                   /* 枠 1021 (G7b)・枠 1022 (G9b) を置いてある */
    struct gf3d_need need;                 /* HAL が検査して続けて発行する束の予約量 */
};
extern struct gf3d gf3d;                   /* 実体は gf3d_objects.c */
u32 gf3d_slot_rd(struct gf_v2 *, u32 id, u32 k);          /* query の枠の k 語目。gf_inst_read32。失敗は 0xffffffff (= 未完了) */
void gf3d_slot_wr(struct gf_v2 *, u32 id, u32 k, u32 v);  /* gf_inst_write32 */

/* 続く now 語が予約に入っていなければ、残り left 語 (上限まで) を取り直す */
static inline int gf3d_room(struct gf2_chan *ch, u32 now, u32 left, u32 dl)
{
    if (ch->rsvd >= now) return 0;
    if (left < now) left = now;
    return gf2_reserve(ch, left > GF2_RESERVE_MAX ? GF2_RESERVE_MAX : left, dl);
}
/* n / d の F32。0 の向きへ切り捨て。1 <= d <= 2^31。浮動小数点も 64 bit の割り算も使わない */
static inline u32 gf3d_f32(i32 n, u32 d)
{
    if (!n) return 0;
    u32 a = n < 0 ? 0u - (u32)n : (u32)n;
    u32 shift = __builtin_clz(a);
    u32 e = 158 - shift;
    u32 q = a << shift;
    if (!(d & (d - 1))) {
        e -= __builtin_ctz(d);
        q >>= 8;
    } else {
        /* Divide the normalized numerator once. Only large denominators
         * need more fractional bits than fit in the initial quotient. */
        e -= 8;
        u32 r = q % d;
        q /= d;
        if (q >= 0x1000000u) {
            shift = 8 - __builtin_clz(q);
            q >>= shift;
            e += shift;
        }
        while (q < 0x800000u) {
            q <<= 1; r <<= 1; --e;
            if (r >= d) { r -= d; q |= 1; }
        }
    }
    return (n < 0 ? 0x80000000u : 0) | e << 23 | (q & 0x7fffffu);
}

/* 連続して積む短い命令。各ヘッダとデータの境目は gf2_emit と同じ。 */
#define GF3D_PACKET(m, ...)                                                   \
    ((sizeof((u32[]){__VA_ARGS__}) / sizeof(u32) << GF2_METHOD_COUNT_SHIFT) | \
     (GF3D_SUBC << GF2_METHOD_SUBCHANNEL_SHIFT) | (m)), __VA_ARGS__
#define GF3D_BATCH(ch, dl, ...) do {                                      \
    const u32 data_[] = { __VA_ARGS__ };                                  \
    u32 words_ = sizeof(data_) / sizeof(data_[0]);                         \
    int rc_ = gf3d_room(ch, words_, words_, dl);                           \
    if (rc_) return rc_;                                                  \
    gf2_push_reserved(ch, data_, words_);                                  \
} while (0)

/* Incrementing methods. Stop at the first push error. */
#define GF3D_EMIT(ch, dl, method, ...) do {                               \
    const u32 data_[] = { __VA_ARGS__ };                                  \
    int rc_ = gf2_emit(ch, GF3D_SUBC, method, false, data_,               \
                       sizeof(data_) / sizeof(data_[0]), dl);             \
    if (rc_) return rc_;                                                  \
} while (0)

static inline bool gf3d_target_format(u32 fmt)
{
    return fmt == GFX2_FMT_RGB565 || fmt == GFX2_FMT_XRGB8888 ||
           fmt == GFX2_FMT_ARGB8888 || fmt == GFX2_FMT_Z16 || fmt == GFX2_FMT_Z24S8;
}

static inline bool gf3d_float_color(u32 fmt)
{
    return fmt == GFX2_FMT_RGBA16F || fmt == GFX2_FMT_RGBA32F || fmt == GFX2_FMT_R32F;
}

int gf3d_defaults(struct gf_v2 *, u32 dl);
u32 gf3d_format_bytes(u32 fmt);
int gf3d_level(struct gf_v2 *, const struct gfx2_surf *, const GFX2_3dRef *,
               u32 *off, u32 *pitch, u32 *linear);
int gf3d_init(struct gf3_ctx *, struct gf2_chan *, u32 dl);
int gf3d_check(struct gf_v2 *, const struct gfx2_ext *);
int gf3d_emit(struct gf_v2 *, const struct gfx2_ext *);
void gf3d_caps(const struct gf_v2 *, GFX2_Caps *);
int gf3d_target_check(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, struct gf3d_need *);
struct gf3d_view { u32 pos, pitch, w, h; };
int gf3d_target_view(struct gf_v2 *, const struct gf3d_view *, u32 dl);
int gf3d_target(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, u32 dl);
int gf3d_clear_check(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, const GFX2_3dClear *, struct gf3d_need *);
int gf3d_clear(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, const GFX2_3dClear *, u32 dl);
void gf3d_target_caps(GFX2_Caps *);
int gf3d_vertex_check(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, struct gf3d_need *);
int gf3d_vertex(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, u32 dl);
int gf3d_vertex_fixed(struct gf_v2 *, u32 dl);
int gf3d_draw_check(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, const GFX2_3dDraw *, struct gf3d_need *);
int gf3d_draw(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, const GFX2_3dDraw *, u32 dl);
void gf3d_draw_caps(GFX2_Caps *);
int gf3d_state_check(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, struct gf3d_need *);
int gf3d_state(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, u32 dl);
int gf3d_texture_check(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, u32 unit, struct gf3d_need *);
int gf3d_texture(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, u32 unit, u32 dl);
void gf3d_texture_caps(GFX2_Caps *);
int gf3d_fragment_check(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, struct gf3d_need *);
int gf3d_fragment_upload(struct gf_v2 *, const struct gfx2_ext *, u32 dl);
int gf3d_fragment(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, u32 dl);
void gf3d_fragment_caps(GFX2_Caps *);
int gf3d_program_check(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, struct gf3d_need *);
int gf3d_program(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, u32 dl);
int gf3d_constant_check(struct gf_v2 *, const struct gfx2_ext *, const GFX2_3dConstant *, struct gf3d_need *);
int gf3d_constant(struct gf_v2 *, const struct gfx2_ext *, const GFX2_3dConstant *, u32 dl);
void gf3d_program_caps(GFX2_Caps *);
int gf3d_layout(void *ctx, const struct gfx2_surf *, struct gfx2_surf_layout *);
int gf3d_copy_check(struct gf_v2 *, const struct gfx2_ext *, const GFX2_3dCopy *, struct gf3d_need *);
int gf3d_copy(struct gf_v2 *, const struct gfx2_ext *, const GFX2_3dCopy *, u32 dl);
int gf3d_layout_swizzle(const struct gfx2_surf *, struct gfx2_surf_layout *);
void gf3d_copy_caps(GFX2_Caps *);
int gf3d_layout_tiled(struct gf_v2 *, const struct gfx2_surf *, struct gfx2_surf_layout *);
int gf3d_query_check(struct gf_v2 *, const struct gfx2_ext *, const GFX2_3dQuery *, struct gf3d_need *);
int gf3d_query(struct gf_v2 *, const struct gfx2_ext *, const GFX2_3dQuery *, u32 dl);
int gf3d_query_read(struct gf_v2 *, const struct gfx2_ext *, u8 *buf);
int gf3d_raster_ext_check(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, struct gf3d_need *);
int gf3d_raster_ext(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, u32 dl);
void gf3d_query_caps(GFX2_Caps *);
int gf3d_slot_upload(struct gf_v2 *, u32 slot, const u32 *, u32 n, u32 dl);
int gf3d_fragment_put(struct gf_v2 *, const u32 *, u32, u32, u32);
int gf3d_fragment_one(struct gf_v2 *, const struct gfx2_ext *, const struct gfx2_3d_state *, u32);
static inline int gf3d_quad_op(const GFX2_Op *op)
{
    return op->op == GFX2_OP_ALPHA ||
           (op->op == GFX2_OP_COPY && (op->flags & GFX2_F_SRCKEY)) ||
           (op->op == GFX2_OP_LINE && op->sx != op->dx && op->sy != op->dy);
}

int flush_texture(struct gf_v2 *, u32 dl);
int bind_fragment(struct gf_v2 *, u32 slot, u32 control, u32 dl);
u32 *gf3d_quad_attrs(GFX2_3dVertex *, u32 stride, u32 count);
int gf3d_quad_check(struct gf_v2 *, const struct gfx2_exec *);
int gf3d_quad_emit(struct gf_v2 *, const struct gfx2_exec *, u32 dl);

#endif
