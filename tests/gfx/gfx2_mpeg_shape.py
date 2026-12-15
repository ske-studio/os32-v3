"""D6 §2 shape."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_shape",
        ["userland/lib/gfx/v2/mpeg_shape.c"],
        {1: "fields", 2: "coefficients", 3: "partitions", 4: "taps",
         5: "overlap"},
        gc_sections=True,
        cflags=("-isystem", str(Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) /
                                "i386-elf/include")),
    )
