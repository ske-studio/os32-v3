"""Exercise packed INDEX8 DRAW operations on independent host buffers."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check("gfx2_packed_sw", ["sys/hal/gfx/v2/packed_sw.c", "sys/kern/kstring_c.c"],
               {9: "keyed source rows", 11: "readback pitch"})
