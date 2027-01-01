"""Check routing across ScreenInit, immediate Enter and re-entry."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_trident_route",
        ["sys/dev/video/trident/lifecycle.c", "sys/kern/kstring_c.c"],
        {},
        gc_sections=True)
