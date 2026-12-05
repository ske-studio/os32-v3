"""最終DISPLAY leaseの切替でmode発行と公開各1、通常復元0."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_packed_lease", ["sys/hal/gfx/v2/modeset.c"],
        {
            3: "single mode issue",
        }, gc_sections=True)
