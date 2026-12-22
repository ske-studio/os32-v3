#include "types.h"
#include "bwce/model.h"
static void record_probe(u32 phase)
{
    if (phase == 1 || phase == 2) ++bridge.starts;
    bridge.probe[phase] = ++bridge.tick;
}
static void damage_text(u16 value);
#include "tri.inc"

static void damage_text(u16 value)
{
    for (unsigned i = 0; i < TVRAM_COLS * TVRAM_ROWS; i += 2)
        text_chars[i] = text_attrs[i] = value;
}

static void seed_text(unsigned seed)
{
    for (unsigned i = 0; i < TVRAM_COLS * TVRAM_ROWS; ++i) {
        text_chars[i] = seed + i;
        text_attrs[i] = seed - i;
    }
}

static int reject_client(const struct tri_mode *mode, u32 bytes, bool final)
{
    return final ? TRI_E_RESOURCE : configure(mode, bytes, final);
}

static void check_restore(unsigned seed)
{
    for (unsigned i = 0; i < TVRAM_COLS * TVRAM_ROWS; ++i)
        if (text_chars[i] != seed + i || text_attrs[i] != seed - i)
            pc98_host_exit(57);
    if (!bridge.probe[5] || bridge.probe[5] >= bridge.route_off ||
        bridge.route_off >= bridge.restore || bridge.restore >= bridge.probe[6] ||
        bridge.writes != 2 || bridge.dbc != 0x8f || bridge.bad || bridge.locked)
        pc98_host_exit(52);
}

void _start(void)
{
#include "setup.inc"
    bridge = (struct bwce_model){.id=0x12378086, .dbc=0x8f, .flags=0x200};
    seed_text(10000);
    gfx_prepare_backend();
    gfx_client_to_gshell();
    if (gfx_enter_for(owner, 1, &a, &gen) || !diag) pc98_host_exit(51);
    struct trident_device *d = diag->context;
    if (!bridge.route_on || bridge.route_on >= bridge.drop ||
        bridge.drop >= bridge.probe[2] || bridge.probe[2] >= bridge.first_transfer ||
        bridge.dbc != 0x8d || bridge.bad || bridge.locked) pc98_host_exit(51);
    chip.pc98_initialized = true;
    if (trident_enter(d) || trident_present(d, 0, 0, 8, 8) ||
        trident_present(d, 0, 0, 8, 8) || bridge.roots != 1 ||
        bridge.selects != 1 || bridge.reads != 1 || bridge.writes != 1 ||
        bridge.root_selects != 1 || bridge.starts != 2) pc98_host_exit(55);
    if (trident_leave(d)) pc98_host_exit(52);
    check_restore(10000);

    bridge = (struct bwce_model){.id=0x12378086, .dbc=0x8f};
    seed_text(20000);
    if (trident_enter(d) || bridge.dbc != 0x8d || trident_close(d) ||
        trident_close(d)) pc98_host_exit(52);
    check_restore(20000);

    /* A different upper nibble distinguishes restoration from a fixed 0x8f. */
    bridge = (struct bwce_model){.id=0x12378086, .dbc=0x9f};
    if (trident_route_enable(d) || bridge.dbc != 0x9d || trident_route_disable(d) ||
        bridge.dbc != 0x9f || bridge.writes != 2 || bridge.bad) pc98_host_exit(54);

    unsigned ids[] = {0x12378087, 0x12368086};
    for (unsigned i = 0; i < 2; ++i) {
        bridge = (struct bwce_model){.id=ids[i], .dbc=0x8f};
        if (trident_route_enable(d) || trident_route_disable(d) ||
            bridge.roots != 1 || bridge.selects || bridge.writes ||
            bridge.bad || bridge.locked) pc98_host_exit(53);
    }
    bridge = (struct bwce_model){.id=0x12378086, .dbc=0x8d};
    if (trident_route_enable(d) || trident_route_disable(d) || bridge.writes ||
        bridge.reads != 1 || bridge.selects != 1 || bridge.bad || bridge.locked)
        pc98_host_exit(54);
    bridge = (struct bwce_model){.id=0x12378086, .dbc=0x8f};
    seed_text(30000);
    resources.configure = reject_client;
    gfx_backend_trident.init();
    if (d->active || d->failed_step != TRI_STEP_CLIENT) pc98_host_exit(56);
    check_restore(30000);
    pc98_host_exit(0);
}
