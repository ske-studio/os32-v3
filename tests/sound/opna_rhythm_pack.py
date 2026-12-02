"""Verify wire format, repeatable encoding and rhythm-only synth playback."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run


def verify(config):
    sys.path.insert(0, str(Path("tools").resolve()))
    from mkpkg import load_plan, plan_packages
    packages, _ = plan_packages(load_plan("build/packages.yaml"), ".")
    path = "/sys/share/mucom88/rhythm.pak"
    copies = [(name, dict(files)[path]) for name, _, files in packages if path in dict(files)]
    if copies != [("normal", "build/out/rhythm.pak")]:
        raise Failure("rhythm pack distribution")
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        for name in ("first", "second"):
            run(sys.executable, "tools/pack_opna_rhythm.py", "lib/mucom88/rhythm", tmp/name)
        data = (tmp/"first").read_bytes()
        if data != (tmp/"second").read_bytes():
            raise Failure("pack encoding differs")
        exe = tmp/"codec"
        run("rustc", "--edition=2021", "-Awarnings", "--test",
            "tests/support/fixtures/mucom88/rhythm_pack.rs", "-o", exe)
        result = subprocess.run([exe], env={**os.environ, "RHYTHM_PACK": str(tmp/"first")}, capture_output=True, text=True)
        if result.returncode:
            raise Failure(result.stdout)


if __name__ == "__main__":
    main(lambda config: None, verify)
