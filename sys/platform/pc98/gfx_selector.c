/* PC-98 display provider: backend candidates, the GFX= preference, probing and
 * the 9801 fallback. (第 5 段 B4: sys/hal/gfx/gfx_core.c から移した。順と条件は不変。)
 * ここではハードウェアを設定しない — probe と、共通側の mode の確定だけ。 */
#include "gfx_config.h"
#include "os32_gfx2.h"
#include "sys/dev/video/trident/trident_display.h"
#include "sys/dev/video/cirrus/cirrus_display.h"
#include "sys/platform/pc98/video/pc98_video.h"
#include "display_provider.h"
#include "gfx_lifecycle.h"
#include "geforce_contract.h"
#include "kcg_contract.h"
#include "os32_kapi_shared.h"
#include "pgalloc.h"      /* LEDGER_SF_* */
#include "kprintf.h"

/* probe 順のバックエンド一覧。速い/高機能な順に前から並べ、最初に probe() が
 * 1 を返したものを使う (Cirrus → PEGC → 9801)。
 * 9801 の probe は常に 1 なので、末尾が必ず受け皿になる。 */
static const struct gfx_provider g_backend_list[] = {
    { .v1 = &gfx_backend_trident, .driver = "trident", .connector_type = GFX2_CONN_VGA,
      .shim_scanout_formats = (1UL << GFX2_FMT_INDEX8) | (1UL << GFX2_FMT_RGB565) | (1UL << GFX2_FMT_XRGB8888) }, /* Explicit selection only. */
    { .v1 = &gfx_backend_geforce, .driver = "geforce", .connector_type = GFX2_CONN_VGA,
      .shutdown_on_switch = true, .stop_before_detach = true }, /* Explicit selection only. */
    { .v1 = &gfx_backend_cirrus, .driver = "cirrus", .connector_type = GFX2_CONN_VGA }, /* Cirrus GD54xx アクセラレータ (H3)。ID 5Bh のみ */
    { .v1 = &gfx_backend_pegc, .driver = "pegc", .connector_type = GFX2_CONN_PC98_ANALOG },   /* 9821 PEGC 256 色 (H2)。9801 では probe が 0 */
    { .v1 = &gfx_backend_pc98, .driver = "pc98", .connector_type = GFX2_CONN_PC98_ANALOG,
      .display_per_plane = true, .start_selected_mode = pc98_start_selected_mode }    /* 9801 標準グラフィック (H1)。最後の受け皿 */
};

const struct gfx_provider *display_provider_for(const GfxBackend *be)
{
    for (u32 i = 0; be && i < sizeof(g_backend_list) / sizeof(g_backend_list[0]); i++)
        if (g_backend_list[i].v1 == be) return &g_backend_list[i];
    return NULL;
}

#include "gfx_selector_lifecycle.inc"

static int backend_pref;

int display_provider_preference(void) { return backend_pref; }
int gfx_get_backend_pref(void) { return backend_pref; }
int cirrus_explicitly_selected(void) { return backend_pref == GFX_PREF_CIRRUS; }

void gfx_set_backend_pref(int pref)
{
    if (pref != GFX_PREF_PC98 && pref != GFX_PREF_PEGC &&
        pref != GFX_PREF_CIRRUS && pref != GFX_PREF_GEFORCE &&
        pref != GFX_PREF_TRIDENT)
        pref = GFX_PREF_AUTO;
    backend_pref = pref;
}

u32 display_provider_ledger(const GfxBackend *be)
{
    return be == &gfx_backend_pc98 ? LEDGER_SF_PC98 :
           be == &gfx_backend_pegc ? LEDGER_SF_PEGC :
           be == &gfx_backend_cirrus ? LEDGER_SF_CIRRUS :
           be == &gfx_backend_trident ? LEDGER_SF_TRIDENT :
           be == &gfx_backend_geforce ? LEDGER_SF_GEFORCE : 0;
}

/* Missing module stubs do not count as a Cirrus hardware probe. */
static int cirrus_probed;

int gfx_cirrus_probed(void)
{
    return cirrus_probed;
}

static int gfx_probe_backend(const GfxBackend *backend)
{
    if (!backend->modes || !backend->probe) return 0;
    if (backend == &gfx_backend_cirrus && backend->init) cirrus_probed = 1;
    return backend->probe();
}

void display_provider_each(void (*fn)(GfxBackend *be, void *arg), void *arg)
{
    for (u32 i = 0; i < sizeof(g_backend_list) / sizeof(g_backend_list[0]); i++) {
        GfxBackend *be = g_backend_list[i].v1;
        if (!be) continue;
        if (be == &gfx_backend_trident || be == &gfx_backend_geforce) {
            if (be == g_backend) fn(be, arg);
            continue;
        }
        /* Enumeration must not set cirrus_probed or configure hardware. */
        if (be->modes && be->probe && be->probe()) fn(be, arg);
    }
}

GfxBackend *display_provider_select(int pref, int legacy200,
                                    display_select_mode_fn select_mode)
{
    int i;
    int n = (int)(sizeof(g_backend_list) / sizeof(g_backend_list[0]));

    /* 強制指定 (GFX=) は probe より先に効く。
     * pc98 は probe をまったく行わない (9801 は最後の受け皿なので常に成功)。
     * pegc は probe だけは通す — 実機に PEGC が無ければ描けないので、
     * 失敗したら従来どおり 9801 へ落とす。 */
    if (pref == GFX_PREF_PC98) {
        select_mode(&gfx_backend_pc98, legacy200);
        return &gfx_backend_pc98;
    }
    if (pref == GFX_PREF_PEGC ||
        pref == GFX_PREF_CIRRUS || pref == GFX_PREF_GEFORCE ||
        pref == GFX_PREF_TRIDENT) {
        const GfxBackend *want = pref == GFX_PREF_TRIDENT ? &gfx_backend_trident :
                                pref == GFX_PREF_GEFORCE ? &gfx_backend_geforce : (pref == GFX_PREF_CIRRUS)
                                     ? &gfx_backend_cirrus
                                     : &gfx_backend_pegc;
        /* Refresh Trident's descriptor/error state before the selection probe,
         * so a failed ScreenInit can be retried. prepare performs no device I/O. */
        if (want == &gfx_backend_trident && want && want->prepare) want->prepare();
        for (i = 0; i < n; i++) {
            /* weak 宣言なので未リンクなら要素が 0 (→ 9801 へ落ちる) */
            if (!g_backend_list[i].v1) continue;
            if (g_backend_list[i].v1 != want) continue;
            if (gfx_probe_backend(g_backend_list[i].v1) &&
                select_mode(g_backend_list[i].v1, legacy200))
                return g_backend_list[i].v1;
            break;
        }
        if (pref == GFX_PREF_TRIDENT) {
            GFX_ScreenInfo info;
            int rc = want && want->query ? want->query(&info) : OS32_ERR_NOSYS;
            if (!rc) rc = OS32_ERR_INVAL; /* probe/layout rejection */
            kprintf(KLOG_ATTR, "[gfx] trident stage=select rc=%d -> pc98\n", rc);
        }
        select_mode(&gfx_backend_pc98, legacy200);
        return &gfx_backend_pc98;
    }

    for (i = 0; i < n; i++) {
        /* weak 宣言のバックエンド (未リンクなら 0) を飛ばす。
         * → sys/include/gfx_hal.h の gfx_backend_pegc の注記 */
        if (!g_backend_list[i].v1 || g_backend_list[i].v1 == &gfx_backend_geforce ||
            g_backend_list[i].v1 == &gfx_backend_trident) continue;
        if (gfx_probe_backend(g_backend_list[i].v1)) {
            if (!select_mode(g_backend_list[i].v1, legacy200)) break;
            return g_backend_list[i].v1;
        }
    }
    select_mode(&gfx_backend_pc98, legacy200);
    return &gfx_backend_pc98;   /* フォールバック */
}

int display_provider_font_ready(void)
{
    return kcg_module_ready();
}

#pragma weak gf_display_owner_exit
void gfx_owner_exit(int id)
{
    if (gf_display_owner_exit) gf_display_owner_exit(id);
}

bool gfx_foreground_due(u32 now) { return geforce_fg_due(now); }
void gfx_foreground_poll(void) { geforce_foreground_poll(); }
