"""Observe physical routes independently of the session provider model."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx import gfx2_trident_draw as tri, gfx2_gf_display as gf
from tests.support.gfx2_host import main, run_cases, settle

FIX = Path("tests/support/fixtures/gfx2")


def devices(tmp):
    # Reuse module setup through the first successful shell entry.
    source = (FIX / "gfx2_trident_draw.c").read_text()
    helpers, setup = source.split("void _start(void)\n{")
    (tmp / "tri.inc").write_text(helpers)
    setup = setup[:setup.index("    if (!gfx_selected_selfcheck())")]
    (tmp / "setup.inc").write_text(setup.replace(".arm=arm", ".arm=track_arm"))
    wraps = ["gfx_enter_for", "v1_bridge_retire", "trident_state_save", "trident_state_restore", "trident_close",
             "trident_route_enable", "trident_route_disable", "trident_sync_bind", "gfx2_pal_set"]
    for packed, direct, parent in [(0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 0, 4),
                                   (0, 0, 3), (0, 1, 3), (0, 0, 5), (0, 0, 2)]:
        yield ([*tri.UNITS, "sys/dev/pci/pci_decode.c"],
               [*tri.OPTIONS, "-DTRI_HANDOFF", *(f"-Wl,--wrap={name}" for name in wraps), "-I"+str(tmp), "-I"+str(FIX)],
               [f"-DTRI_DIRECT={direct}", f"-DTRI_PARENT_CASE={parent}", f"-DPACKED_CHILD={packed}"])

    # Use the RAM scanout and channel from the two-head display test.
    source = (FIX / "gfx2_gf_display.c").read_text()
    (tmp / "gf.inc").write_text(source[:source.index("void _start(void)")].replace("height=32", "height=480"))
    slots = gf.table_fields("backend_geforce.c", "GfxBackend geforce_backend_ops = {",
                            ("init", "child_defaults", "present_rect", "enter", "leave", "shutdown"))
    (tmp / "home.inc").write_text(slots)
    flip = gf.table_fields("display/links.c", "display_ops=(struct gf4_test_ops){", ("flip", "stop_secondary", "gamma", "linear_lut"))
    (tmp / "flip.inc").write_text(flip)
    backend = tmp / "backend.c"
    backend.write_text('#define GF_HANDOFF_BACKEND\n#include "gfx2_handoff_devices.c"\n')
    flags = ["-I"+str(tmp), "-I"+str(FIX), "-Wl,--wrap=paging_gfx2_map,--wrap=gfx2_mode_apply", "-DGF_PRODUCTION_MODULE", "-DCASE=4",
             "-DOF_FIXTURE=0", "-Wl,--wrap=layer_head_new,--wrap=gfx2_dirty_alloc", "-D__cdecl=", "-DOS32_GEFORCE_MODULE",
             "-Wl,--wrap=pgalloc_alloc_n_owner,--wrap=pgalloc_free_n_owner,--wrap=gf_v2_start,--wrap=gf_v2_stop",
             "-fdata-sections", "-Itests/support/fixtures/input_policy"]
    units = [p for p in gf.UNITS if not p.endswith("/backend_geforce.c")]
    for heads, scenario in [(1, 16), (2, 17), (1, 14), (1, 15), (1, 13), (2, 13), (1, 0), *((1 if case == 5 else 2, case) for case in range(13))]:
        yield ([*units, backend, "sys/hal/gfx/sync/a0_weak.c", "sys/dev/video/geforce/gf_load_state.c",
                "sys/hal/gfx/v2/cursor_layer.c", "sys/dev/video/geforce/display/dpms.c",
                "sys/dev/video/geforce/display/flip.c", "sys/dev/video/geforce/display/gamma.c"],
               flags, ["-DGF_HANDOFF", "-DRECOVERY=13", f"-DPARENT_HEADS={heads}", f"-DHANDOFF_CASE={scenario}"])


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        cases = list(devices(Path(tmp)))
        for result in run_cases("gfx2_handoff_devices", cases, gc_sections=True):
            settle(result, {1: "GF handoff", 19: "Trident parent", 41: "initial route", 42: "Trident save",
                            43: "Trident route", 44: "Trident CUI", 45: "Trident palette",
                            46: "packed child explicit mode", 47: "packed child re-entry",
                            48: "Trident stop order", 49: "Trident pixels", 50: "Trident reselect"})


if __name__ == "__main__":
    main(lambda config: None, verify)
