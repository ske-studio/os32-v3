"""200行のPRAM各byte・empty・DP・帰線と14箇所の停止再開、入口から100/200msの期限を照合."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_planar_budget", ["sys/hal/gfx/v2/modeset.c", "sys/hal/gfx/v2/extended.c"],
        {
            4: "scroll trace",
            2: "resume interrupted step",
            6: "entry stop deadline",
            5: "remaining fence budget",
        }, gc_sections=True)
