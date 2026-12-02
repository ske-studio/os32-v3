"""Compare the clocked PSG and ADPCM against the scalar OPNA at chip boundaries."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run

FIXTURE = Path("tests/support/fixtures/opna_mix")
SCALAR = Path("tests/support/fixtures/sndl_frames/reference")
PRODUCT = Path("lib/os32_opna/src")


def library(out, name, source):
    root = out / name
    root.mkdir()
    modules = ["state", "tables", "psg", "adpcm"]
    wrapper = "".join(f"pub mod {module};\n" for module in modules)
    for module in modules:
        code = (source / f"{module}.rs").read_text()
        if name == "candidate" and module == "psg":
            code = "use crate::{CountMultiply, WeightReads, NOISE};\n" + code
            code = code.replace(".wrapping_mul(", ".counted_mul(")
            code = code.replace("const WEIGHT:", "const RAW_WEIGHT:")
            code += "\nconst WEIGHT: WeightReads = WeightReads(RAW_WEIGHT);\n"
            code = code.replace("levels.map(weighted_row)", "levels.map(|l| crate::VoiceRow(weighted_row(l)))")
            signature = "fn noise_bits(mut phase: u32, step: u32, ticks: u32) -> u32 {"
            code = code.replace(signature, signature + "\nNOISE.set(NOISE.get() + 1);")
        if name == "candidate" and module == "adpcm":
            code = code.replace("fn interpolation_sum(", "pub fn interpolation_sum(")
        (root / f"{module}.rs").write_text(code)
    if name == "candidate":
        wrapper += (FIXTURE / "work.rs").read_text()
    (root / "lib.rs").write_text(wrapper)
    run("rustc", "--edition=2021", "--crate-name", name, "--crate-type=rlib",
        "-O", "-Coverflow-checks=yes", root / "lib.rs", "--out-dir", out)


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        library(out, "scalar", SCALAR)
        library(out, "candidate", PRODUCT)
        binary = out / "compare"
        run("rustc", "--edition=2021", "-O", "-Coverflow-checks=yes", "-L", out, FIXTURE / "compare.rs", "-o", binary)
        if subprocess.run([binary]).returncode:
            raise Failure("OPNA PCM or operation count")


if __name__ == "__main__":
    main(lambda config: None, verify)
