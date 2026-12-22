"""Observe VGA byte accesses through the real OF provider and backend."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_of_session import run_cases
from tests.support.media import main


def verify(config):
    run_cases("680abcd", ["-DTEST_OF_DAC"])


if __name__ == "__main__":
    main(lambda config: None, verify)
