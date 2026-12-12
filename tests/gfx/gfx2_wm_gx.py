"""Run gshell's Rust tests and exercise its compositor against a recording GX."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import tomllib

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run


def verify(config):
    with Path("tests/registry.toml").open("rb") as stream:
        row = next(r for r in tomllib.load(stream)["check"] if r["id"] == "gfx2_wm_gx")
    if row["arch"] != {"host": [config]}:
        raise Failure("expected one host configuration")
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp).resolve()
        shell = out / "shell"
        api = out / "api"
        shutil.copytree("sdk/rust/os32api/src", api)
        shutil.copytree("userland/gshell/src", shell)
        # Host std owns allocation, panic and the test harness entry point.
        lib = api / "lib.rs"
        lib.write_text(lib.read_text().replace("#[global_allocator]", "").replace("#[panic_handler]", ""))
        lib = shell / "lib.rs"
        lib.write_text(lib.read_text().replace("#![no_std]", "extern crate std;").replace("#[no_mangle]", ""))
        shutil.copy("tests/support/fixtures/gfx2/wm_gx.rs", shell)
        with (shell / "fullscreen.rs").open("a") as f:
            f.write('\n#[path = "wm_gx.rs"] mod wm_gx;\n')
        env = dict(os.environ, OS32_SOURCE_ROOT=str(Path.cwd()), OUT_DIR=str(out),
                   CARGO_MANIFEST_DIR=str(Path("userland/gshell").resolve()))

        def rustc(*args):
            subprocess.run(["rustc", "--edition=2021", "-Awarnings", *args], check=True, env=env)

        rustc("userland/gshell/build.rs", "-o", out / "build")
        subprocess.run([out / "build"], check=True, env=env)
        for name, src in [("os32api", api / "lib.rs"), ("os32_font", "userland/lib/font/src/lib.rs")]:
            rustc("--crate-type=rlib", "--crate-name", name, src, "--out-dir", out)
        run("gcc", "-ffunction-sections", "-D__cdecl=", "-Isdk/include/os32", "-Isdk/include",
            "-Isys/include", "-c", "lib/utf8.c", "-o", out / "utf8.o")
        exe = out / "gshell-tests"
        rustc("--test", "-O", "-C", f"link-arg={out}/utf8.o", "--extern", f"os32api={out}/libos32api.rlib",
              "--extern", f"os32_font={out}/libos32_font.rlib", lib, "-o", exe)
        result = subprocess.run([exe, "--test-threads=1"], stdout=subprocess.PIPE, text=True)
        if result.returncode or "wm_gx::draw_and_present ... ok" not in result.stdout:
            raise Failure(result.stdout)
        print(result.stdout)


if __name__ == "__main__":
    main(lambda config: None, verify)
