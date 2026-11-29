"""Run foreground child, command transitions and display cleanup in the PC-98 loader."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.input_policy_abi import build
from tests.support.fixtures.input_policy.loader import run
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        if run(config, Path(tmp)):
            raise Failure("foreground interrupt boundary mismatch")


if __name__ == "__main__":
    main(build, verify)
