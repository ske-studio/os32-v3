"""D6 §2 integer IDCT in natural coefficient order."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_idct",
        ["userland/lib/gfx/v2/mpeg_idct.c", "userland/lib/gfx/v2/x86/mpeg_idct_fast.c", "userland/lib/gfx/v2/x86/mpeg_mc_fast.c"],
        {},
        cflags=("-isystem", str(Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) /
                                "i386-elf/include")),
    )
