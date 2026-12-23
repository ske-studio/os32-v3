"""Check inventory peaks and actual replacement failures with the file KAPI fixture."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main
from tests.system.hsync_samesize import run_probe


def verify(config):
    output = run_probe("-DSPACE_PROBE")
    if "estimate=0 blocks=12,14,269,272" not in output.splitlines():
        raise Failure(f"wrong replacement peak or allocation: {output}")
    if (output.count("FAIL /hd0/bin/gshell.bin reason=no_space err=-4") != 2 or
            [line for line in output.splitlines() if line.startswith("single=")] !=
            ["single=1 old=A temp=0 writes=0", "single=1 old=A temp=0 writes=1"]):
        raise Failure(f"wrong individual replacement: {output}")
    if (output.count("SPACE reason=no_space need_kb=17 free_kb=16 short_kb=1") != 2 or
            output.count("stop=1 writes=0 suspends=0") != 2 or "(dry-run)" not in output):
        raise Failure(f"wrong preflight: {output}")


if __name__ == "__main__":
    main(lambda config: None, verify)
