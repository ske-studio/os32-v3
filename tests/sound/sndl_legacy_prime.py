"""Exercise the V86 startup sequence with the real microsecond-clock synth."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        opna = Path(tmp) / "opna.so"
        exe = Path(tmp) / "prime"
        run("rustc", "--edition=2021", "--crate-type=cdylib", "-Cpanic=abort", "-O",
            "lib/os32_opna/src/lib.rs", "-o", opna)
        run("cc", "-O2", "-ffunction-sections", "-Wno-attributes", "-Wl,--gc-sections",
            "-Wl,--export-dynamic-symbol=synth_panic", "-Isdk/include", "-Isdk/include/os32",
            "-I.", "tests/support/fixtures/sndl_soft_feed/legacy_prime.c",
            *(Path("userland/lib/snd") / (name + ".c")
              for name in ("chip", "fmvoice", "pump", "render", "mix", "panic")),
            opna, "-o", exe)
        if subprocess.run(["qemu-x86_64", exe]).returncode:
            raise Failure("legacy prime reserve")


if __name__ == "__main__":
    main(lambda config: None, verify)
