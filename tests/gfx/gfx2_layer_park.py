"""Observe the address space used by normal finish and parked STOP teardown."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.fixtures.input_policy.loader import run
from tests.support.media import Failure, main


def verify(config):
    source = Path("tests/support/fixtures/gfx2/gfx2_layer_park.c")
    with tempfile.TemporaryDirectory() as tmp:
        rc = run(config, Path(tmp), loader_source=source)
    if rc:
        reason = {1: "park setup", 2: "normal finish master PD", 3: "park drain lifetime"}
        raise Failure(reason.get(rc, f"park probe exit {rc}"))


if __name__ == "__main__":
    main(lambda config: None, verify)
