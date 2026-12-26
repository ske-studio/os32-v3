"""Run gshell's Rust tests and exercise its compositor against a recording GX."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run
from tools.gen_messages import emit, read_po


def verify(config):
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
        fixtures = Path("tests/support/fixtures/gfx2")
        with (shell / "modal.rs").open("a") as f:
            f.write((fixtures / "close_confirm.rs").read_text())
        shutil.copy("tests/support/fixtures/gfx2/wm_gx.rs", shell)
        with (shell / "fullscreen.rs").open("a") as f:
            f.write('\n#[path = "wm_gx.rs"] pub(crate) mod wm_gx;\n')
        env = dict(os.environ, OS32_SOURCE_ROOT=str(Path.cwd()), OUT_DIR=str(out),
                   CARGO_MANIFEST_DIR=str(Path("userland/gshell").resolve()))

        run("gcc", "-c", "userland/lib/msg/fe_rules.c", "-o", out / "fe.o")
        with (shell / "startmenu.rs").open("a") as f:
            f.write('\npub(crate) fn program_rows() -> usize { m().nitems }\n')

        def rustc(*args):
            subprocess.run(["rustc", "--edition=2021", "-Awarnings", *args], check=True, env=env)

        rustc("userland/gshell/build.rs", "-o", out / "build")
        subprocess.run([out / "build"], check=True, env=env)
        for name, src in [("os32api", api / "lib.rs"), ("os32_font", "userland/lib/font/src/lib.rs")]:
            rustc("--crate-type=rlib", "--crate-name", name, src, "--out-dir", out)
        run("gcc", "-ffunction-sections", "-D__cdecl=", "-Isdk/include/os32", "-Isdk/include",
            "-Isys/include", "-c", "lib/utf8.c", "-o", out / "utf8.o")
        if Path("os32-userland/Makefile").is_file():
            # Compile the actual callbacks against a host UI and file-operation stubs.
            editor = Path("os32-userland/userland/rust/edit_gui/src")
            source = (editor / "lib.rs").read_text()
            callbacks = []
            for name in ("message", "make_path", "open_path", "save_now", "save_failed", "save_path",
                         "ask_save_as", "save_as", "ask_open", "confirm_save", "quit_now", "request_close",
                         "on_click", "on_modal"):
                start = source.index(f"    fn {name}(")
                callbacks.append(source[start:source.index("\n    }", start) + 6])
            callbacks = "impl Editor {\n" + "\n".join(callbacks) + "\n}"
            constants = [line for line in source.splitlines()
                         if line.startswith(("const PEND_", "const PATH_CAP", "const LOAD_CAP", "const CFG_"))]
            start = source.index("#[derive(Clone, Copy, PartialEq, Eq)]")
            constants.append(source[start:source.index("\n}", start) + 2])
            start = source.index("fn fmt_i32(")
            constants.append(source[start:source.index("\n}", start) + 2])
            (out / "editor.rs").write_text("\n".join(constants) + "\n" + (fixtures / "editor_close.rs").read_text() + callbacks)
            shutil.copy(editor / "doc.rs", out)
            shutil.copy("userland/rust/libos32gui/src/textcore.rs", out)
            rustc("--test", out / "editor.rs", "--extern", f"os32api={out}/libos32api.rlib",
                  "-C", f"link-arg={out}/fe.o", "-C", f"link-arg={out}/utf8.o", "-o", out / "editor")
            run(str(out / "editor"), "--exact", "editor_actions")
        else:
            print("NOT_APPLICABLE: editor actions require os32-userland")
        run("gcc", "-Ilib", "-c", "tests/support/fixtures/gfx2/wm_mode.c", "-o", out / "mode.o")
        run("gcc", "-ffunction-sections", "-D__cdecl=", "-Isdk/include/os32", "-Isdk/include",
            "-c", "userland/lib/msg/os32_msg.c", "-o", out / "msg.o")
        exe = out / "gshell-tests"
        args = ("--test", "-C", "relocation-model=static", "--cfg", 'feature="lanstim"', "-O", "-C", f"link-arg={out}/msg.o", "-C", f"link-arg={out}/fe.o", "-C", f"link-arg={out}/utf8.o", "-C", f"link-arg={out}/mode.o", "--extern", f"os32api={out}/libos32api.rlib",
              "--extern", f"os32_font={out}/libos32_font.rlib", lib, "-o", exe)
        rustc(*args)
        result = subprocess.run([exe, "--test-threads=1"], stdout=subprocess.PIPE, text=True)
        if result.returncode or "wm_gx::draw_and_present ... ok" not in result.stdout:
            raise Failure(result.stdout)
        print(result.stdout)

        # The host lookup returns the embedded string. Exercise the actual Japanese
        # catalogue through the same row builder and layout at 640 pixels.
        ja = read_po(Path("assets/i18n/ja.po"))
        en = read_po(Path("assets/i18n/en.po"))
        emit(out, {k: ja[k] if k in ja and ja[k][0] else v for k, v in en.items()}, ja, True)
        with (shell / "modal.rs").open("a") as f:
            f.write(Path("tests/support/fixtures/gfx2/settings_ja.rs").read_text())
        rustc(*args)
        result = subprocess.run([exe, "--test-threads=1", "--exact", "modal::settings_ja", "modal::close_confirm"], stdout=subprocess.PIPE, text=True)
        if result.returncode or "modal::settings_ja ... ok" not in result.stdout or "modal::close_confirm ... ok" not in result.stdout:
            raise Failure(result.stdout)
        print(result.stdout)


if __name__ == "__main__":
    main(lambda config: None, verify)
