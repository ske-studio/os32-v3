"""Trident module DRAW, display synchronization and fixed-mode selection."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_pc98_bind import FLAGS, SOURCES
from tests.support.gfx2_host import main, run_cases, settle

PARTS = ("trident_body backend_trident trident_draw probe regs default_dac state_save "
         "state_restore pc98_init vram mode_640 present palette screen video accel cursor layer_cursor layer_video "
         "ddc1 dpms lifecycle").split()
UNITS = [*SOURCES, *(f"sys/dev/video/trident/{name}.c" for name in PARTS),
         "sys/platform/pc98/ra266_bwce.c",
         "sys/platform/pc98/video/route_ra266.c", "tests/support/fixtures/gfx2/trident_device_fake.c",
         *(f"sys/hal/gfx/sync/sync_{name}.c" for name in ("bind", "gap", "storage", "write"))]
OPTIONS = ["-Itests/support/fixtures/gfx2/bwce", *FLAGS, "-DMODE_LAYERS", "-Wl,--wrap=layer_reeval", "-DTRIDENT_HOST_DRAW", "-Wl,--wrap=ledger_surface_regen,--wrap=trident_regs_bind,--wrap=paging_lease_unmap",
           "-Wl,--wrap=ring3_user_range_ok,--wrap=ring3_user_range_writable",
           "-Wl,--wrap=gfx2_mode_apply,--wrap=gfx2_palette_update",
           "-Wl,--wrap=tri_video_stop,--wrap=tri_mode_set,--wrap=gfxsync_write_rows"]

def verify(config):
    cases = [([*UNITS, "sys/dev/pci/pci_decode.c"], [*OPTIONS, "-DTRI_BOOT_TEST"], [f"-DTRI_DIRECT={direct}", f"-DTRI_PARENT_CASE={parent}"])
             for direct, parent in ((0, 0), (1, 0), (0, 1), (1, 1), (0, 2), (0, 3), (1, 3), (0, 4), (0, 5), (1, 5))]
    cases.append((cases[0][0], cases[0][1], [*cases[0][2], "-DTRI_REALLOC_FAIL"]))
    cases.append((cases[0][0], cases[0][1], [*cases[0][2], "-DTRI_DECLINE"]))
    for result in run_cases("gfx2_trident_draw", cases, gc_sections=True):
        settle(result, {
            1: "Trident module setup", 2: "Trident enter", 3: "unexpected hardware access",
            4: "Trident bind", 5: "Trident partial pixels", 6: "Trident fixed mode",
            11: "Trident raw lock", 12: "Trident unmap", 13: "Trident caps",
            14: "Trident stop refusal", 15: "Trident reset failure", 16: "Trident recovery",
            17: "Trident sparse pixels", 18: "Trident window", 19: "Trident parent",
            20: "Trident copy", 21: "Trident initial DAC", 22: "Trident palette",
            23: "Trident RGB565 parent restore", 24: "packed DRAW pixels and guards",
            25: "packed DRAW last row permissions", 26: "DIRECT fill and lock",
            27: "DIRECT masked fill and lock", 28: "Trident BAR reservation",
            29: "Trident CLIENT owner", 30: "Trident init release", 31: "Trident decline",
            32: "Trident released surface regen",
            33: "Trident post-probe selected sources/bind/BB",
            34: "Trident gap reset",
        })


if __name__ == "__main__":
    main(lambda config: None, verify)
