"""Exercise PC-98 window through the product HAL and provider."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.gfx.gfx2_pc98_bind import FLAGS, SOURCES
from tests.support.gfx2_host import main, run_cases, settle

def verify(config):
    units = [*SOURCES, "sys/kern/exec/shell_service.c"]
    cases = [(units, FLAGS, [f"-DWINDOW_TRIP={trip}"]) for trip in (0, 1)]
    for result in run_cases("gfx2_pc98_window", cases, gc_sections=True):
        settle(result, {
            1: "PC-98 enter", 2: "PC-98 WM table and surfaces", 3: "PC-98 I/O",
            5: "PC-98 window bind", 6: "PC-98 window copy and present",
            7: "PC-98 window free", 8: "PC-98 window return",
        })


if __name__ == "__main__":
    main(lambda config: None, verify)
