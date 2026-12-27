"""Inspect the GUI shlib and its inputs before static linking resolves SDAREL."""
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "sdk")]
from os32x_hdr import OS32X_FLAG_PPC32, parse_header
from tests.support.media import Failure, PPC_MAKE, main, make

LIB = Path("build/out/ppc-powermac/user/gui-shlib/libos32gui")
CONTEXT = LIB.parent / "context.o"


def build(config):
    make(*PPC_MAKE, "ppc-gui-shlib")


def check_sda(inputs):
    relocs = subprocess.check_output(["readelf", "-Wr", *inputs], text=True)
    if "SDAREL" in relocs:
        raise Failure("GUI SDAREL relocation")


def verify(config):
    # A small-data object can fail to link before an image is available.
    make(*PPC_MAKE, str(CONTEXT))
    check_sda([CONTEXT])
    build(config)
    record = json.loads(LIB.with_suffix(".inputs.json").read_text())
    check_sda([p for p in record["selected"] if p.endswith((".o", ".a"))])
    header = parse_header(LIB.with_suffix(".shlib").read_bytes())
    if not header["flags"] & OS32X_FLAG_PPC32:
        raise Failure("GUI PPC32 missing")
    if header["text_size"] + header["bss_size"] > 128 * 4096:
        raise Failure("GUI exceeds 128 pages")


if __name__ == "__main__":
    main(build, verify)
