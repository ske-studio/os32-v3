"""Exercise the gshell sequencer with a recording Chip on the host."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        api = out / "api"
        shutil.copytree("sdk/rust/os32api/src", api)
        # The host test harness provides allocation and panic handling.
        lib = api / "lib.rs"
        lib.write_text(lib.read_text().replace("#[global_allocator]", "").replace("#[panic_handler]", ""))
        run("rustc", "--edition=2021", "--crate-type=rlib", "--crate-name=os32api", lib, "--out-dir", out)
        exe = out / "se"
        run("rustc", "--edition=2021", "--test", "userland/gshell/src/se.rs",
            "--extern", f"os32api={out}/libos32api.rlib", "-o", exe)
        result = subprocess.run([exe, "--exact", "tests::playback"], stdout=subprocess.PIPE, text=True)
        if result.returncode or "tests::playback ... ok" not in result.stdout:
            raise Failure(result.stdout)
        print(result.stdout)


if __name__ == "__main__":
    main(lambda config: None, verify)
