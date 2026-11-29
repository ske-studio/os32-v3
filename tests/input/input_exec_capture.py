"""Exercise PC-98 RUNNING capture at the physical keyboard entry."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.input_policy_abi import build, verify
from tests.support.media import main


if __name__ == "__main__":
    main(build, lambda config: verify(config, capture=True))
