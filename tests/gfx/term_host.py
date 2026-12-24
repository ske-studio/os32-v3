from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main


def verify(config):
    src = Path("userland/rust/t5a_display/src").resolve()
    modules = ("boundary clipboard inject input launch paint prompt session "
               "sink state status storage view").split()
    probe = "".join(f'#[path = "{src}/{name}.rs"] mod {name};\n' for name in modules)
    with tempfile.TemporaryDirectory() as tmp:
        rustc = ["rustc", "--edition=2021", "-L", tmp, "--out-dir", tmp]
        for lib in ("libos32term", "libos32term_render"):
            subprocess.run(rustc + ["--crate-type=rlib", "--crate-name", lib,
                                    f"userland/{lib}/src/lib.rs"], check=True)
            rustc.extend(["--extern", f"{lib}={tmp}/lib{lib}.rlib"])
        renderer = Path(tmp) / "renderer"
        subprocess.run(rustc + ["--test", "userland/libos32term_render/src/lib.rs",
                                "-o", renderer], check=True)
        subprocess.run([renderer], check=True)
        exe = Path(tmp) / "term"
        subprocess.run(rustc + ["--test", "-Adead_code", "-", "-o", exe],
                       input=probe, text=True, check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
