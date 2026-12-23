/* ======================================================================== */
/*  BACKEND_CIRRUS.C — Cirrus GD54xx アクセラレータバックエンド (票 H3)      */
/*                                                                          */
/*  640x480 / 8bpp パックドピクセル。**クライアント面はカード VRAM の        */
/*  非表示領域**に置き、commit (present_rect) で表示面へエンジン BLT する。   */
/*  これで契約 G4 の「commit 前の描画は表示面に出ない」をソフトウェア        */
/*  バックエンド (主記憶バックバッファ) と同じ強さで守る (DESIGN §8、        */
/*  API_CONTRACTS G4 の 2026-09-05 改訂)。                                   */
/*                                                                          */
/*  層は 3 枚 (DESIGN §6):                                                   */
/*    このファイル      HAL の契約 (probe/init/query/present/palette/…)      */
/*    sys/dev/video/cirrus/wab_cirrus.c   チップ (SR/GR/CR、BitBLT、DAC)                  */
/*    sys/platform/pc98/video/cirrus/wab_glue_xe10.c ボード (ポート翻訳、ID、リレー、VRAM 窓)       */
/*  ここには VGA レジスタ番号も PC-98 のポート番号も書かない。               */
/*                                                                          */
/*  [HW1]: HAL 内の Cirrus バックエンドだけで自前の 2D エンジンを使う。     */
/*                                                                          */
/*  **bb_base はリニア窓の中の非表示面** (票 H3b, 2026-09-06)。               */
/*  H3 の時点では Xe10 内蔵の CPU 窓が 32KB のバンク窓しかなく               */
/*  (sys/platform/pc98/wab_xe10.h §3)、300KB のクライアント面を線形アドレスで一望       */
/*  できないため bb_base = NULL / bb_size = 0 にしていた。結果、libos32gfx の */
/*  CPU 描画 (gshell / gdi_test) は Cirrus では #PF していた。               */
/*  H3b で 0FABh レジスタ 02h の **2MB リニア窓** (§4) を採用し、            */
/*  窓の番地は 2026-09-29 に 01000000h から v3 のデバイス窓の帯 FE000000h へ  */
/*  移した (16MB 超の RAM と重なるため。sys/platform/pc98/wab_xe10.h §4)。帯の PT は     */
/*  paging_init が静的に持つ。以後 CPU 直書きはすべてこの窓越しで、バンク切替 */
/*  は使わない。                                                             */
/*    FE000000h + 000000h  表示面      (CPL=3 へは見せない)                  */
/*    FE000000h + 04B000h  クライアント面 = bb_base、300KB                   */
/*  **Cirrus は NP21/W 互換のためだけ** (ユーザー決定 2026-09-29): auto では   */
/*  NP21/W 上でしかボードの ID を読みにいかない (cirrus_probe の段 2)。      */
/*  窓は master と共有 PT では **supervisor + PCD** のまま。CPL=3 には      */
/*  CLIENT 面だけを私有 lease VA に写し、PCD/PWT を保持する。表示面と       */
/*  デバイス窓の恒等 alias は USER にしない (契約 G4、e11b2)。              */
/* ======================================================================== */

#include "sys/dev/video/cirrus/cirrus_display.h"
#include "kdebug_measure.h"
#include "memmap.h"
#include "../../../hal/gfx/gfx_internal.h"   /* gfx.h, pc98.h, memmap.h */
#include "gfx_hal.h"
#include "paging.h"
#include "pgalloc.h"
#include "kstring.h"
#include "kprintf.h"
#include "../../../hal/gfx/palette.h"
#include "os32_kapi_shared.h"
#include "wab_glue.h"       /* -Idrivers (INC_GFX) */
#include "../../../platform/pc98/video/cirrus/wab_glue_xe10.h"
#include "wab_cirrus.h"
#include "cirrus_module.h"
#include "cirrus_draw.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#ifdef OS32_CIRRUS_MODULE
#define gfx_backend_cirrus (*cirrus_context->backend)
#define gfx_counters (*cirrus_context->counters)
#define gfx_current_height (*cirrus_context->height)
#define gfx_flip_enabled (*cirrus_context->flip)
#define gfx_display_page (*cirrus_context->page)
#define CIRRUS_BACKEND_TABLE cirrus_backend_ops
#else
#define CIRRUS_BACKEND_TABLE gfx_backend_cirrus
#endif
#include "np2sysp.h"       /* np2_detect: auto で Xe10 を試すのは NP21/W だけ */

/* ------------------------------------------------------------------------ */
/*  画面ジオメトリと VRAM の割り付け ([C4] 三層定数)                         */
/*                                                                          */
/*  Xe10 内蔵 CL-GD5430 の VRAM は実機 1MB / NP21/W では 4MB                 */
/*  ([N] pc98_cirrus_vga_setvramsize: gd54xxtype<=0xff → CIRRUS_VRAM_SIZE)。 */
/*  1MB でも収まるように前から詰める:                                        */
/*    000000h  表示面      640x480x1B = 4B000h                               */
/*    04B000h  クライアント面 (非表示) 同じ大きさ                            */
/*    096000h  塗りつぶし用 8x8 モノクロパターン (8 バイト、8B 境界)         */
/* ------------------------------------------------------------------------ */
/* 面の割り付けの整合 (票 H3b)。クライアント面の先頭と大きさはページ境界で
 * なければならない — exec は gfx_bb_phys_range() の範囲を 4KB 単位で
 * USER マップするので、ずれると表示面の一部まで CPL=3 に見えてしまう。
 * リニア窓の側 (先頭がページ境界か / VRAM が収まるか) はボードの値なので
 * コンパイル時には見えない。probe() が実行時に確かめる。 */
STATIC_ASSERT((CIRRUS_CLIENT_OFF & (PAGE_SIZE - 1)) == 0,
              cirrus_client_page_aligned);
STATIC_ASSERT((CIRRUS_SURFACE_SIZE & (PAGE_SIZE - 1)) == 0,
              cirrus_surface_page_multiple);
/* 起動時の ⑥ (gfx_core.c gfx_boot_reserve) は probe を待たずに面を SURFACE へ
 * 登録する (TASK_T1_LEDGER §3-8、B9)。そこでの位置と大きさ (リニア窓の先頭 +
 * MEM_GFX_BB8_SIZE、同じ大きさ) がこの割り付けと一致すること。 */
STATIC_ASSERT(CIRRUS_CLIENT_OFF == MEM_GFX_BB8_SIZE &&
              CIRRUS_SURFACE_SIZE == MEM_GFX_BB8_SIZE && CIRRUS_VIS_OFF == 0,
              cirrus_surfaces_match_ledger);

#define CIRRUS_DAC_BITS 6
#define CIRRUS_MODE_480 0
static const GfxMode cirrus_modes[] = {
    {CIRRUS_WIDTH, CIRRUS_HEIGHT, GFX_FMT_PACKED8, CIRRUS_DAC_BITS, CIRRUS_MODE_480, 0, CIRRUS_PITCH}
};

/* パレット (契約 G8)。0〜15 はシステム色、16〜255 を貸す。 */
#define CIRRUS_LEASE_FIRST  16
#define CIRRUS_LEASE_COUNT  (GFX_PAL_ENTRIES(GFX_FMT_PACKED8_BPP) - CIRRUS_LEASE_FIRST)

/* KAPI の輝度は 4bit (0〜15)、VGA DAC は 6bit (0〜63)。
 * (v<<2)|(v>>2) で両端がぴったり合う (0→0, 15→63)。
 * PEGC (8bit DAC) の ×17 と同じ趣旨のスケーリング (票 H2c)。 */
#define CIRRUS_PAL6_REPLICATE_SHIFT 2
#define CIRRUS_DAC_MAX 63
#define CIRRUS_INIT_FILL_OPS 2

/* CPU 直書きに切り替える閾値 (画素数)。
 * BLT 1 回はレジスタ書き込み 20 本前後 (blt_setup + モード + ROP + 起動) で、
 * 1 本の OUT は VRAM 書き込み数回分 (DESIGN §8)。十数ピクセル角 = 16x16 =
 * 256 画素あたりで釣り合うので、そこを境にする。カウンタ (hw_ops と
 * io_accesses) で実測してから動かすこと。 */
#define CIRRUS_CPU_DIRECT_PIXELS 256

/* ------------------------------------------------------------------------ */
/*  内部状態                                                                */
/* ------------------------------------------------------------------------ */
static WabGlue *s_glue     = (WabGlue *)0;
static int      s_probed   = 0;
static int      s_probe_ok = 0;
static int      s_active   = 0;   /* init 済み = 拡張モード中か */
static enum { RELAY_98, RELAY_EXTERNAL, RELAY_PENDING } s_relay;
#ifdef KDEBUG_MEASURE
static u32      s_io_mark  = 0;   /* glue->io_count の前回値 */
#endif
static u8      *s_lin      = (u8 *)0;  /* リニア窓の先頭 (= VRAM オフセット 0) */

/* グルーが出した I/O の本数を契約 G7 のカウンタへ移す。
 * 層をまたいで gfx_counters を触らせないための緩衝 (DESIGN §7-3)。 */
#ifdef KDEBUG_MEASURE
static void cirrus_sync_io(void)
{
    if (!s_glue) return;
    gfx_counters.io_accesses += (s_glue->io_count - s_io_mark);
    s_io_mark = s_glue->io_count;
}
#else
#define cirrus_sync_io() ((void)0)
#endif

/* ------------------------------------------------------------------------ */
/*  リニア窓越しの CPU 書き込み (票 H3b)                                     */
/*                                                                          */
/*  窓は VRAM オフセット 0 から 2MB が連続して見えるので、バンクを合わせる    */
/*  必要が無い ([N] cirrus_linear_writeb は addr &= cirrus_addr_mask する     */
/*  だけで GR09 を見ない。詳細は sys/platform/pc98/wab_xe10.h §4)。                     */
/*  範囲だけは必ず確かめる — 窓の外へ書くと、そこは Not-Present なので        */
/*  カーネルが #PF で落ちる。                                                */
/* ------------------------------------------------------------------------ */
static int cirrus_lin_ok(u32 vram_off, u32 len)
{
    if (!s_lin || !s_glue) return 0;
    if (vram_off > s_glue->lin_size) return 0;
    return (len <= s_glue->lin_size - vram_off);
}

static void cirrus_cpu_fill(u32 vram_off, u32 pitch, int w, int h, u8 color)
{
    int row;
    for (row = 0; row < h; row++) {
        u32 off = vram_off + pitch * (u32)row;
        if (!cirrus_lin_ok(off, (u32)w)) return;
        kmemset(s_lin + off, color, w);
    }
}

static void cirrus_cpu_write(u32 vram_off, const u8 *src, u32 len)
{
    if (!cirrus_lin_ok(vram_off, len)) return;
    kmemcpy(s_lin + vram_off, src, len);
}

/* init 途中の失敗: ハードウェア側のリニア窓 (レジスタ 02h) を閉じ、記述子を
 * 空にする。**ページは剥がさない** — 窓の予約と写像は起動時の ⑥ が 1 回だけ
 * 行い、probe / init が失敗しても永久に保持する (TASK_T1_LEDGER §3-8、
 * T1-R5)。NP21/W はレジスタへの 0 を捨てる (wab_xe10.h §4) が、窓の番地は
 * 実 RAM の外 (装置の予約) なので present のまま残しても誰も踏まない。
 * 二度呼んでも無害。 */
static void cirrus_linear_off(void)
{
    if (s_glue && s_glue->linear_enable) s_glue->linear_enable(0);
    s_lin = (u8 *)0;
    gfx_backend_cirrus.bb_base = (u8 *)0;
    gfx_backend_cirrus.bb_size = 0;
}

/* ------------------------------------------------------------------------ */
/*  probe — Xe10 内蔵 (ID 5Bh) + Cirrus チップが居るか                       */
/*                                                                          */
/*  段取り:                                                                 */
/*    1. 副作用のない識別 (cirrus_identify、起動時の ⑥ も同じものを使う) と、 */
/*       ⑥ が窓を予約・写像して面を SURFACE に登録していること (probe は    */
/*       自分で予約も写像もしない、TASK_T1_LEDGER §3-8)。識別で見るのは:     */
/*       窓を張れるか。窓に RAM が登録されていたら (物理地図で見る。RAM の   */
/*       上端では決めない — docs/design/mm/pgalloc.md#落とし穴) 張ってはいけないし、32bit   */
/*       の物理空間に収まっていること。PEGC の                              */
/*       probe と同じ理屈 (backend_pegc.c 段 2)。バンク窓 (F60000h、グルーが */
/*       reg 01h で既定に固定する) と、H3b で採用したリニア窓 (FE000000h、   */
/*       CPU 描画の本命) の両方を見る。                                      */
/*    2. **ボードの ID を読みにいってよいか**。Cirrus は NP21/W 互換のため    */
/*       だけ (ユーザー決定 2026-09-29) なので、auto では NP21/W の上に居る  */
/*       ときだけ進む (np2_detect = I/O 07EFh の "NP2" 応答)。この門で       */
/*       np2_detect の検出通信 (07EFh へ OUT 3 回 + IN 最大 7 回) が auto の */
/*       probe 1 回ごとに 1 組増える。ポートはマウスの初期化 (mouse_init)   */
/*       が毎回の起動で既に叩いている 07EFh だけで新しいポートは無いが、    */
/*       回数は増える。                                                     */
/*       `GFX=cirrus` の明示時は利用者の指定を優先して進む (検出通信なし)。  */
/*       実機 (Ra266 = PCI の Trident) で 0FAAh / 0FABh を無用に叩かない。   */
/*    3. ボードグルーの ID 判定。9801 や WAB 非搭載機はここで確実に落ちる    */
/*       ので、以降の VGA ポート叩きは走らない = 回帰ゼロ。                  */
/*    4. チップの解錠キー往復 (SR6)。                                        */
/*  1 だけ先に見るのは、窓が張れないなら ID が合っても使えないため。         */
/* ------------------------------------------------------------------------ */
static int cirrus_probe(void)
{
    s_glue = &wab_glue_xe10;
    if (s_probed) return s_probe_ok;
    s_probed = 1;
    s_probe_ok = 0;

    if (!cirrus_identify() ||
        !ledger_surface_find(LEDGER_SF_CIRRUS, LEDGER_ROLE_CLIENT)) return 0;

    /* 段 2: auto では NP21/W の上でだけボードの ID を読む (上の段取りの注記)。 */
    if (!cirrus_explicitly_selected() && !np2_detect()) return 0;

    if (!s_glue->probe || !s_glue->probe()) { cirrus_sync_io(); return 0; }
    if (!wab_cirrus_probe(s_glue))          { cirrus_sync_io(); return 0; }

    cirrus_sync_io();
    s_probe_ok = 1;
    return 1;
}

/* ------------------------------------------------------------------------ */
/*  パレット初期化 (PEGC と同じ色並び — 同じ絵が出ることが条件)              */
/*    0〜15  : 9801 の 16 色をそのまま (4bit → 6bit)                         */
/*    16〜231: 6x6x6 の色立方                                                */
/*    232〜255: グレースケール 24 段                                         */
/* ------------------------------------------------------------------------ */
static u8 cirrus_pal6(u8 v)
{
    u8 x = (u8)(v & GFX_PALETTE_COMPONENT_MASK);
    return (u8)((x << CIRRUS_PAL6_REPLICATE_SHIFT) | (x >> CIRRUS_PAL6_REPLICATE_SHIFT));
}

static u32 expand6(u8 component)
{
    return (component * 255u + CIRRUS_DAC_MAX / 2) / CIRRUS_DAC_MAX;
}

static void cirrus_dac_set(int index, u8 r, u8 g, u8 b)
{
    u32 color = expand6(r) << 16 | expand6(g) << 8 | expand6(b);
    wab_cirrus_dac_set(s_glue, index, r, g, b);
    gfx2_pal_set(index, 1, &color);
}

int cirrus_apply_palette(void *provider, u32 first, u32 count, const u32 *rgb)
{
    struct cirrus_display *d = provider;
    for (u32 i = 0; i < count; ++i) {
        u32 c = rgb[i];
        wab_cirrus_dac_set(d->glue, first + i, (u8)(c >> 16) >> 2,
                           (u8)(c >> 8) >> 2, (u8)c >> 2);
    }
    cirrus_sync_io();
    return 0;
}

static void cirrus_palette_init(void)
{
    /* 6x6x6 立方の各段 (0〜63 の 6 段) と灰色 24 段。PEGC の 0〜255 表を
     * 6bit へ落としたもの (51/255 ≒ 12/63)。 */
    static const u8 cube[GFX_PALETTE_CUBE_LEVELS] = { 0, 12, 25, 38, 50, 63 };
    const PaletteEntry *sys = palette_get_all();
    int i, r, g, b;

    for (i = 0; i < GFX_PAL_ENTRIES(GFX_FMT_PLANAR4_BPP); i++) {
        cirrus_dac_set(i, cirrus_pal6(sys[i].r),
                           cirrus_pal6(sys[i].g), cirrus_pal6(sys[i].b));
    }

    i = CIRRUS_LEASE_FIRST;
    for (r = 0; r < GFX_PALETTE_CUBE_LEVELS; r++) {
        for (g = 0; g < GFX_PALETTE_CUBE_LEVELS; g++) {
            for (b = 0; b < GFX_PALETTE_CUBE_LEVELS; b++) {
                cirrus_dac_set(i++, cube[r], cube[g], cube[b]);
            }
        }
    }
    for (b = 0; i < GFX_PAL_ENTRIES(GFX_FMT_PACKED8_BPP); i++, b++) {
        /* 8bit 値を 0..63 に正規化し、最近傍に丸める。 */
        unsigned gray8 = GFX_PALETTE_GRAY_FIRST + b * GFX_PALETTE_GRAY_STEP;
        u8 v = (u8)((gray8 * CIRRUS_DAC_MAX + 127) / 255);
        cirrus_dac_set(i, v, v, v);
    }
}

/* ------------------------------------------------------------------------ */
/*  init — 640x480 / 256 色を立ち上げる                                      */
/*                                                                          */
/*  gfx_init() が probe で選ばれた直後に 1 回だけ呼ぶ (H1 レビュー ⑤)。      */
/*  リレーは触らない — 画面を奪うのは enter() の仕事 (DESIGN §8: リレーの    */
/*  切替はミリ秒単位 + モニタ再同期なので enter/leave のときだけ)。          */
/* ------------------------------------------------------------------------ */
static void cirrus_init(void)
{
    const GfxMode *mode = gfx_backend_mode(&gfx_backend_cirrus);
    u8 pattern[CIRRUS_PATTERN_LEN];
    int i;

    if (!cirrus_probe()) return;

    /* 再設定中も窓は開いている。FF82h と窓の起動は初回だけ。 */
    if (!s_active && s_glue->init) {
        s_glue->init();
        /* FF82h 後の出力は未確定。enter 前に失敗しても leave で 98 に戻す。 */
        s_relay = RELAY_PENDING;
    }

    /* リニア窓は起動時の ⑥ (gfx_core.c gfx_boot_reserve) が予約 → master PD
     * への写像 (**supervisor + PCD**、写像範囲 = lin_size の 2MB だけ、decode
     * 4MB は予約だけ) を probe より前に 1 回だけ済ませている (TASK_T1_LEDGER
     * §3-8、T1-R5)。ここでは張らない。共有 PT の恒等 alias は起動後も
     * supervisor のまま維持し、CPL=3 には CLIENT 面だけを私有 lease VA で
     * 貸す (契約 G4、e11b2)。表示面は貸さない。
     * PCD: CPU が書いた画素を BLT エンジンが読むので、CLIENT の lease
     * 写像でも backing の PCD/PWT を保持する。 */
    s_lin = (u8 *)P2V(s_glue->lin_base);

    if (wab_cirrus_setup_8bpp(s_glue, mode->width, mode->height,
                              mode->pitch, CIRRUS_VIS_OFF) != 0) {
        kprintf(ATTR_YELLOW, "[cirrus] mode setup failed\n");
        goto failed;
    }

    /* 塗りつぶし用パターン: 全ビット 1 の 8x8 モノクロ。
     * CL-GD5430 には専用の塗りつぶし機能が無く、色展開でこれを敷き詰める
     * のが唯一の道 (sys/dev/video/cirrus/wab_cirrus.c 冒頭の注記)。 */
    for (i = 0; i < CIRRUS_PATTERN_LEN; i++) pattern[i] = 0xFF;
    wab_cirrus_set_fill_pattern(s_glue, CIRRUS_PATTERN_OFF);
    cirrus_cpu_write(CIRRUS_PATTERN_OFF, pattern, (u32)CIRRUS_PATTERN_LEN);

    /* 両面をクリアする。NP21/W はリセット時に VRAM を **FFh** で埋めるので
     * ([N] cirrus_reset の memset(vram_ptr, 0xff, …))、消さないと真っ白から
     * 始まる。リニア窓越しに CPU で消すこともできるが 600KB のバス転送に
     * なるので、エンジンの塗りで消す (アクセラレータの正しい使い方)。 */
    if (wab_cirrus_fill(s_glue, CIRRUS_VIS_OFF, mode->pitch, mode->width, mode->height, 0) ||
        wab_cirrus_fill(s_glue, CIRRUS_CLIENT_OFF, mode->pitch, mode->width, mode->height, 0))
        goto failed;
    KDEBUG_ACCOUNT(gfx_counters.hw_ops += CIRRUS_INIT_FILL_OPS);

    cirrus_palette_init();

    /* --- バックバッファ記述子 (票 H3b) ---
     * クライアント面はリニア窓の中の非表示面。libos32gfx はここへ CPU で
     * 直接描き、commit (present_rect) がエンジン BLT で表示面へ運ぶ。
     * exec は gfx_bb_phys_range() でこの 300KB だけをアプリ PD で USER へ
     * 昇格させる (表示面の PTE は supervisor のまま = 契約 G4)。位置と大きさは
     * ⑥ が登録した SURFACE (Cirrus の CLIENT) から引く — gfx_bb_phys_range と
     * 同じ情報源 (B9)。probe が SURFACE の存在を確かめている。 */
    {
        const struct ledger_surface *sf =
            ledger_surface_find(LEDGER_SF_CIRRUS, LEDGER_ROLE_CLIENT);
        gfx_backend_cirrus.bb_base = P2V(sf->first * PAGE_SIZE);
        gfx_backend_cirrus.bb_size = sf->npages * PAGE_SIZE;
    }

    /* HAL 共通の状態。ハードウェアページ切替は使わない
     * (表と裏の入れ替えではなく、非表示面から表示面への BLT で commit する)。 */
    gfx_current_height = mode->height;
    gfx_backend_cirrus.bb_pitch = mode->pitch;
    gfx_flip_enabled = 0;
    gfx_display_page = 0;

    cirrus_sync_io();
    cirrus_display = (struct cirrus_display){s_glue, s_lin};
    s_active = 1;
    return;

failed:
    /* ここで諦めると gfx_core は 9801 へ落ち、以後 leave() も
     * shutdown() も呼ばれない。リレーは自分で 98 側へ戻しておく
     * (glue->init の FF82h が NP21/W ではリレーを倒しているため)。
     * ハードのリニア窓を閉じ、記述子を消す。PTE は保持する。 */
    cirrus_linear_off();
    s_glue->relay(0);
    s_active = 0;
    s_relay = RELAY_98;
    s_probe_ok = 0;
    cirrus_sync_io();
}

/* ------------------------------------------------------------------------ */
/*  query — 能力ビットと画面情報 (契約 G5)。副作用なし・冪等。               */
/* ------------------------------------------------------------------------ */
static int cirrus_query(GFX_ScreenInfo *info)
{
    const GfxMode *mode = gfx_backend_mode(&gfx_backend_cirrus);
    GfxFormatDesc desc;
    int i;
    if (!info || !mode || !gfx_format_desc(mode->format, &desc)) return OS32_ERR_INVAL;

    info->width  = mode->width;
    info->height = (u16)CIRRUS_HEIGHT;
    info->bpp    = desc.bpp;
    info->format = mode->format;

    /* 能力ビット (票 H3 作業 4):
     *  HW_FILL / HW_BLT = 1。初めて立つ。塗りと矩形転送を 2D エンジンが行う。
     *  TEXT_OVERLAY = 0。リレーがアクセラレータ側に倒れている間、98 の
     *    テキスト VRAM は画面に出ない (別系統の映像出力なので合成されない)。
     *  PAGE_FLIP = 0。表示面は 1 枚で、commit は非表示面からの BLT。 */
    info->flags  = GFX_CAP_HW_FILL | GFX_CAP_HW_BLT;

    info->lease_mask  = 0;
    info->lease_first = (u16)CIRRUS_LEASE_FIRST;
    info->lease_count = (u16)CIRRUS_LEASE_COUNT;
    for (i = 0; i < (int)(sizeof(info->reserved) / sizeof(info->reserved[0])); i++) info->reserved[i] = 0;
    return 0;
}

/* 画面矩形へのクリップ。戻り値 0 = 空になった。 */
static int cirrus_clip(int *x, int *y, int *w, int *h)
{
    const GfxMode *mode = gfx_backend_mode(&gfx_backend_cirrus);
    return gfx_clip_screen(x, y, w, h, mode->width, mode->height);
}

/* ------------------------------------------------------------------------ */
/*  present_rect — クライアント面 (非表示) → 表示面 へエンジン BLT           */
/*                                                                          */
/*  契約 G4: commit したぶんだけが表示面に現れる。描画中の半端な状態は       */
/*  非表示面にしか無いので、途中で screenshot を撮っても前フレームのまま。   */
/*  CPU は 1 バイトも運ばないので present_bytes は増やさない (契約 G7 は     */
/*  「present で表示面へ書いたバイト数」= CPU が運んだ量)。                  */
/*  計測の像の commits は gfx_present.c の present_dirty_packed が 1 周に     */
/*  つき 1 にそろえるので、ここでは矩形ごとに 1 ずつ足しておく。             */
/* ------------------------------------------------------------------------ */
static int cirrus_present_rect(int x, int y, int w, int h)
{
    const GfxMode *mode = gfx_backend_mode(&gfx_backend_cirrus);
    u32 off;

    if (!s_active) return OS32_ERR_STALE;
    if (!cirrus_clip(&x, &y, &w, &h)) return OS32_ERR_INVAL;

    off = (u32)y * mode->pitch + (u32)x;
    wab_cirrus_copy(s_glue, CIRRUS_VIS_OFF + off, CIRRUS_CLIENT_OFF + off,
                    mode->pitch, mode->pitch, w, h);
    KDEBUG_ACCOUNT(gfx_counters.hw_ops++);
    KDEBUG_ACCOUNT(gfx_counters.commits++);
    cirrus_sync_io();
    return 0;
}

/* ------------------------------------------------------------------------ */
/*  set_palette — 連続する count 項目を差し替える (rgb は 3B/項目、0〜15)     */
/* ------------------------------------------------------------------------ */
static void cirrus_set_palette(int first, int count, const u8 *rgb)
{
    int k;
    if (!s_active || !rgb) return;
    for (k = 0; k < count; k++) {
        int idx = first + k;
        u8 r = rgb[k * GFX_RGB_COMPONENTS + GFX_RGB_R];
        u8 g = rgb[k * GFX_RGB_COMPONENTS + GFX_RGB_G];
        u8 b = rgb[k * GFX_RGB_COMPONENTS + GFX_RGB_B];
        if (idx < 0 || idx >= GFX_PAL_ENTRIES(GFX_FMT_PACKED8_BPP)) continue;
        wab_cirrus_dac_set(s_glue, idx, cirrus_pal6(r), cirrus_pal6(g),
                           cirrus_pal6(b));
        if (idx < GFX_PAL_ENTRIES(GFX_FMT_PLANAR4_BPP)) palette_shadow_set(idx, r, g, b);
    }
    cirrus_sync_io();
}

/* ------------------------------------------------------------------------ */
/*  fill_rect / blit — 描画プリミティブ (契約 G5 の HW_FILL / HW_BLT)        */
/*                                                                          */
/*  どちらも**クライアント面**に対して行う (表示面には commit でしか触らない)。*/
/*  小さい矩形はエンジンの設定コストのほうが高いので CPU 直書きへ回す        */
/*  (DESIGN §8)。閾値は CIRRUS_CPU_DIRECT_PIXELS。                           */
/* ------------------------------------------------------------------------ */
static int cirrus_fill_rect(int x, int y, int w, int h, u8 color)
{
    const GfxMode *mode = gfx_backend_mode(&gfx_backend_cirrus);
    u32 off;

    if (!s_active) return OS32_ERR_NOSYS;
    if (!cirrus_clip(&x, &y, &w, &h)) return 0;

    off = CIRRUS_CLIENT_OFF + (u32)y * mode->pitch + (u32)x;

    if (w * h <= CIRRUS_CPU_DIRECT_PIXELS) {
        if (wab_cirrus_wait_idle(s_glue) != 0) return OS32_ERR_IO;
        cirrus_cpu_fill(off, mode->pitch, w, h, color);
    } else {
        if (wab_cirrus_fill(s_glue, off, mode->pitch, w, h, color) != 0) {
            cirrus_sync_io();
            return OS32_ERR_IO;
        }
        KDEBUG_ACCOUNT(gfx_counters.hw_ops++);
    }
    cirrus_sync_io();
    return 0;
}

static int cirrus_blit(int dx, int dy, int sx, int sy, int w, int h)
{
    const GfxMode *mode = gfx_backend_mode(&gfx_backend_cirrus);
    u32 doff, soff;
    int cw, ch;

    if (!s_active) return OS32_ERR_NOSYS;
    /* 負の座標は受け付けない (原点をずらすと転送元と転送先の対応が崩れる)。
     * 幅と高さは「両方の矩形が画面に収まる」ところまで縮める。 */
    if (dx < 0 || dy < 0 || sx < 0 || sy < 0) return OS32_ERR_INVAL;
    if (dx >= mode->width || sx >= mode->width) return 0;
    if (dy >= mode->height || sy >= mode->height) return 0;

    cw = w;
    ch = h;
    if (cw > mode->width - dx)  cw = mode->width - dx;
    if (cw > mode->width - sx)  cw = mode->width - sx;
    if (ch > mode->height - dy) ch = mode->height - dy;
    if (ch > mode->height - sy) ch = mode->height - sy;
    if (cw <= 0 || ch <= 0) return 0;

    doff = CIRRUS_CLIENT_OFF + (u32)dy * mode->pitch + (u32)dx;
    soff = CIRRUS_CLIENT_OFF + (u32)sy * mode->pitch + (u32)sx;

    if (wab_cirrus_copy(s_glue, doff, soff, mode->pitch,
                        mode->pitch, cw, ch) != 0) {
        cirrus_sync_io();
        return OS32_ERR_IO;
    }
    KDEBUG_ACCOUNT(gfx_counters.hw_ops++);
    cirrus_sync_io();
    return 0;
}

/* ------------------------------------------------------------------------ */
/*  enter / leave — 映像出力リレーの切替                                     */
/*                                                                          */
/*  リレーはメカニカル (またはアナログスイッチ) + モニタ再同期でミリ秒級な   */
/*  ので、フルスクリーン GFX の前後 = enter/leave でしか動かさない           */
/*  (DESIGN §8)。                                                           */
/*  ⚠ **leave() で必ず 98 側スルーへ戻す**。gfx_shutdown() が leave() →      */
/*  shutdown() の順で呼ぶので、`gfxmode pc98` や CUI 復帰でもここを通る。    */
/* ------------------------------------------------------------------------ */
static void cirrus_enter(void)
{
    if (!s_active || s_relay == RELAY_EXTERNAL) return;
    s_glue->relay(1);
    s_relay = RELAY_EXTERNAL;
    cirrus_sync_io();
}

/* shutdown 単独でも leave の直後でも、一度だけ 98 へ戻す。 */
static void cirrus_leave(void)
{
    if (s_relay == RELAY_98) return;
    s_glue->relay(0);
    s_relay = RELAY_98;
    cirrus_sync_io();
}

/* ------------------------------------------------------------------------ */
/*  shutdown — 98 側の表示へ戻す                                             */
/*  leave() が呼ばれていなくてもリレーは必ず戻す (二重に呼んでも無害)。      */
/*                                                                          */
/*  リニア窓 (ページ) と bb_base は **畳まない** (レビュー #5 ② の追補、      */
/*  2026-09-06)。exec は CPL=3 アプリを起動するたびに gfx_bb_phys_range() の  */
/*  範囲をアプリ PD で USER へ昇格させるが、それは **アプリが gfx_init を     */
/*  呼ぶ前** = 直前の shutdown の後。ここで窓を畳んで bb_base を NULL に      */
/*  戻すと、単独アプリ (gdi_test / hello32) の exec 時点で昇格する範囲が無く、 */
/*  gfx_init 後の最初の描画がクライアント面で #PF する。窓は起動時の ⑥ が    */
/*  一度だけ張り (supervisor + PCD)、以後は剥がさない (TASK_T1_LEDGER §3-8)。 */
/*  ハードウェア側の窓 (レジスタ 02h) も shutdown では開いたまま保つ。       */
/*  窓の無効化を要求し記述子を空にするのは init 途中の失敗                       */
/*  (cirrus_linear_off) だけ。                                               */
/* ------------------------------------------------------------------------ */
static void cirrus_shutdown(void)
{
    if (!s_active) return;
    cirrus_leave();
    wab_cirrus_shutdown(s_glue);
    cirrus_sync_io();
    gfx_current_height = GFX_HEIGHT;
    gfx_backend_cirrus.selected_mode = gfx_mode_pick(&gfx_backend_cirrus, 0);
    s_active = 0;
}

/* ------------------------------------------------------------------------ */
/*  バックエンド表。                                                        */
/*  bb_base / bb_size は init() が SURFACE から埋める (票 H3b・T1e): 非表示面 */
/*  = FE000000h + 04B000h の 300KB。窓が張れるまでは値が決まらないので、      */
/*  静的初期化子では NULL / 0 のまま置く (PEGC と同じ流儀)。                 */
/*  最初の init() で決まったら shutdown() を挟んでも持ち続ける (exec が      */
/*  アプリ起動時に見るため)。NULL に戻るのは init 途中の失敗だけ。           */
/* ------------------------------------------------------------------------ */
static int cirrus_child_defaults(void)
{
    const GfxMode *mode = gfx_backend_mode(&gfx_backend_cirrus);
    if (wab_cirrus_fill(s_glue, CIRRUS_VIS_OFF, mode->pitch, mode->width, mode->height, 0) ||
        wab_cirrus_fill(s_glue, CIRRUS_CLIENT_OFF, mode->pitch, mode->width, mode->height, 0))
        return OS32_ERR_IO;
    cirrus_palette_init();
    return 0;
}

GfxBackend CIRRUS_BACKEND_TABLE = {
    "cirrus-gd54xx",
    cirrus_probe,
    cirrus_init,
    cirrus_query,
    cirrus_shutdown,
    cirrus_present_rect,
    cirrus_set_palette,
    cirrus_enter,
    cirrus_leave,
    cirrus_fill_rect,
    cirrus_blit,
    (u8 *)0,                  /* bb_base: init() が埋める (リニア窓の非表示面) */
    (u32)CIRRUS_PITCH,
    GFX_BB_PACKED8,
    0,                        /* bb_size: init() が埋める (300KB) */
    (void (*)(void))0,        /* prepare: 従来どおり init → shutdown */
    cirrus_modes,
    sizeof(cirrus_modes) / sizeof(cirrus_modes[0]),
    0,                        /* default_mode */
    (const GfxMode *)0         /* selected_mode */,
    .child_defaults = cirrus_child_defaults,
    .set_mode = 0             /* optional display hooks default to unavailable */
};
