"""子の切替後に同じ親像を1回復元、savedと未確定DRAW・dirtyを保持."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check("gfx2_planar_parent", ['sys/hal/gfx/v2/modeset.c', 'sys/hal/gfx/v2/surface.c', 'sys/hal/gfx/v2/display.c', 'sys/hal/gfx/v2/extended.c'],
               {2: "parent leave boundary", 4: "parent image before publication"}, gc_sections=True)
