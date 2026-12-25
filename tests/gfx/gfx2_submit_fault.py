"""Observe submit faults and cross-batch dependencies with delayed hardware completion."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check


if __name__ == "__main__":
    host_check("gfx2_submit_fault", [*BACKING_SOURCES, "sys/hal/gfx/v2/extended.c"], {
        1: "stop at failed emit", 2: "failed reservation and IO",
        3: "healthy prefix and abandoned reservation", 4: "kick failure takes precedence",
        5: "kick records issued fence", 6: "CPU read waits for previous write",
        7: "CPU write waits for previous read", 8: "wait fault stops CPU and suffix",
        9: "old failure stays stale",
        10: "direct preflight", 11: "raw read", 12: "raw changed pixels",
    }, gc_sections=True)
