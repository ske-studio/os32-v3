"""Check the normal installation inputs and the actual OS32X declarations."""
from pathlib import Path
import json
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "sdk")]
from os32x_hdr import OS32X_MAGIC, OS32X_FLAG_GFX, parse_header
from tests.support.media import Failure, main, make

PPC = ["ARCH=ppc", "PLATFORM=powermac", "IMAGE=powermac"]
OUT = Path("build/out")


def build(config):
    make(*(PPC if config == "powermac" else []), "all")


def verify(config):
    if config == "pc98":
        files = json.loads((OUT / "deploy-set.json").read_text())["files"]
        paths = [Path(f["host"]) for f in files if f["guest"] == "/bin/gfxdiag.bin"]
    else:
        root = OUT / "ppc-powermac"
        bins = (root / "root-shell.config").read_text().splitlines()[-1].split()
        paths = [Path(p) for p in bins if Path(p).name == "gfxdiag.bin"]
    if len(paths) != 1 or not paths[0].is_file():
        raise Failure("missing /bin/gfxdiag.bin")
    check_header(paths[0])
    if config == "powermac":
        # Exercise the packaging recipe again after a declaration mutation.
        make(*PPC, "PPC_USER_OUT=" + str(paths[0].parent), "-W", "sdk/mkos32x.py",
             str(paths[0]))
        check_header(paths[0])


def check_header(path):
    blob = path.read_bytes()
    header = parse_header(blob)
    if header["magic"] != OS32X_MAGIC or not header["flags"] & OS32X_FLAG_GFX:
        raise Failure("gfxdiag OS32X GFX missing")


if __name__ == "__main__":
    main(build, verify)
