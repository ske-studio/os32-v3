"""Exercise the Trident CUI command with a synthetic display and clock."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.gfx2_host import main, run_host


def verify(config):
    run_host("tri_cui", [], {1: "tri_cui contract"}, gc_sections=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
