"""D6 §5 LEVEL inverse quantization and mismatch control."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_iq",
        ["userland/lib/gfx/v2/mpeg_words.c",
         "userland/lib/gfx/v2/x86/mpeg_mc_fast.c", "userland/lib/gfx/v2/x86/mpeg_iq_fast.c"],
        {},
        cflags=("-isystem", str(Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) /
                                "i386-elf/include")),
    )
