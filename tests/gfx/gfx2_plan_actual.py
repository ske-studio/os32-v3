"""Compare actual-surface queries and submissions through the two public HAL entries."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_pc98_bind import FLAGS, SOURCES
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gfx2_plan_actual", SOURCES,
               {30: "actual query result or side effects", 31: "preflight batch result or state",
                32: "planner fixture setup", 33: "actual pattern or readback",
                34: "faulted query and empty submission"},
               gc_sections=True, cflags=FLAGS)
