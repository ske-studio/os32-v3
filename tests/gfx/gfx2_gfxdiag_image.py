"""Check the normal installation inputs and the actual OS32X declarations."""
from pathlib import Path
import json
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "sdk"), str(ROOT / "tools")]
from os32x_hdr import OS32X_MAGIC, OS32X_FLAG_GFX, parse_header
from tests.support.media import Failure, main, make, ppc_pkg_series

PPC = ["ARCH=ppc", "PLATFORM=powermac", "IMAGE=powermac"]
OUT = Path("build/out")


def build(config):
    if config == "pc98":
        make("all")


def verify(config):
    if config == "pc98":
        files = json.loads((OUT / "deploy-set.json").read_text())["files"]
        paths = [Path(f["host"]) for f in files if f["guest"] == "/bin/gfxdiag.bin"]
    else:
        root = OUT / "ppc-powermac"
        make(*PPC, "install-product-packages")
        listing = subprocess.check_output(["isoinfo", "-i", root / "root.iso", "-f"], text=True)
        bins = {p.removesuffix(";1").lower() for p in listing.splitlines()}
        series = {name: ppc_pkg_series(root / "hdd", name) for name in ("NORMAL", "DEBUG")}
        for name in ("gfxdiag", "lanbench", "pcm_test", "pcm_play"):
            dest = f"/bin/{name}.bin"
            if dest in bins:
                raise Failure("unexpected RAM root file " + dest)
            entries = series["NORMAL" if name == "gfxdiag" else "DEBUG"]
            if name != "gfxdiag":
                dest = "/usr" + dest
            matches = [data for path, _, data in entries if path == dest]
            if len(matches) != 1 or matches[0] != (root / "user" / ("system" if name == "gfxdiag" else "diag") / Path(dest).name).read_bytes():
                raise Failure("missing or stale " + dest)
        paths = [root / "user/system/gfxdiag.bin"]
    if len(paths) != 1 or not paths[0].is_file():
        raise Failure("missing /bin/gfxdiag.bin")
    check_header(paths[0])
    if config == "powermac":
        # Exercise the packaging recipe again after a declaration mutation.
        make(*PPC, "PPC_USER_OUT=" + str(root / "user"), "-W", "sdk/mkos32x.py",
             str(paths[0]))
        check_header(paths[0])


def check_header(path):
    blob = path.read_bytes()
    header = parse_header(blob)
    if header["magic"] != OS32X_MAGIC or not header["flags"] & OS32X_FLAG_GFX:
        raise Failure("gfxdiag OS32X GFX missing")


if __name__ == "__main__":
    main(build, verify)
