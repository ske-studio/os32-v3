from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.fm_control import run
from tests.support.media import main


def verify(config):
    run(ROOT / "tests/support/fixtures/d88_bios/read.c",
        ["sys/kern/kstring.c", "sys/kern/kstring_c.c", "lib/divdi3.c"], [(".guest", 0x20000)])


if __name__ == "__main__":
    main(lambda config: None, verify)
