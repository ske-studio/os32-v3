"""Trace original deadlines and late I/O through GF mode issue and restore."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    display = "sys/dev/video/geforce/display/"
    host_check(
        "gfx2_tmds_budget", [display + name for name in
                            ("tmds.c", "modeset.c", "save.c", "transaction.c")],
        {1: "original GF deadline", 3: "late post-script MMIO", 4: "late owner restore"},
        gc_sections=True, cflags=("-DGF_PRODUCTION_MODULE",))
