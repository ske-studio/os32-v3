"""Exercise PC-98 pixels through the product HAL and provider."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.gfx.gfx2_pc98_bind import FLAGS, SOURCES
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gfx2_pc98_pixels", [*SOURCES, "sys/kern/gfx/osri/gfx_osri_view.c"],
               {1: "PC-98 enter", 2: "PC-98 DRAW", 3: "PC-98 I/O", 5: "PC-98 submit", 6: "PC-98 plane bits", 7: "PC-98 partial present", 8: "PC-98 full flip", 9: "PC-98 OSRI",
                10: "PC-98 overlapped batch", 11: "PC-98 sparse notification",
                12: "PC-98 bound legacy entry", 13: "PC-98 native query",
                14: "PC-98 USER input", 15: "PC-98 edge READBACK value",
                16: "PC-98 bound legacy entry: adjacent bits after partial present",
                17: "PC-98 full flip: bank contents or DP/WP at A4h",
                18: "planar GET after aliased READBACK",
                19: "PC-98 foreign present", 20: "PC-98 layer setup or raw",
                21: "PC-98 CLIENT layer", 22: "PC-98 repaint rows",
                23: "PC-98 masked layer", 24: "PC-98 DP layer"},
               gc_sections=True, cflags=[*FLAGS, "-DMODE_LAYERS", "-Wl,--wrap=layer_reeval"])
