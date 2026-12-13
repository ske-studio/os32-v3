"""D6 §2 shape and the SDK entry with USER and WM service tables."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_shape",
        [f"userland/lib/gfx/v2/{unit}.c" for unit in ("context", "mpeg_block", "mpeg_shape")],
        {1: "fields", 2: "coefficients", 3: "partitions", 4: "taps",
         5: "overlap", 6: "SDK entry"},
        gc_sections=True,
        cflags=("-isystem", str(Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) /
                                "i386-elf/include")),
    )
