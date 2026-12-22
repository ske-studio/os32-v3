"""Drive both IME key paths with a deterministic segment list."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.ime_convert_keys import probe
from tests.support.media import main


def verify(config):
    probe("tests/support/fixtures/ime_convert_keys/bun.c")


if __name__ == "__main__":
    main(lambda config: None, verify)
