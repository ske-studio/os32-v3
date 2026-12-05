from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gfx2_session_handoff", ["sys/kern/exec/appslot.c"],
               {1: "unarmed child refused"}, cflags=["-Itests/support/fixtures/input_policy"], gc_sections=True)
