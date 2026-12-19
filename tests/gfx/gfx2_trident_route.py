"""Check routing across ScreenInit, immediate Enter and re-entry."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_trident_route",
        ["sys/dev/video/trident/lifecycle.c"],
        {1: "ScreenInit route", 2: "immediate Enter route",
         3: "Leave route", 4: "re-entry route"},
        gc_sections=True)
