"""D6 §5 LEVEL inverse quantization and mismatch control."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_iq",
        ["userland/lib/gfx/v2/mpeg_iq.c"],
        {1: "intra DC", 2: "inter sign", 3: "saturation order",
         4: "extremes", 5: "negative even tail", 6: "negative odd tail"},
        cflags=("-isystem", str(Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) /
                                "i386-elf/include")),
    )
