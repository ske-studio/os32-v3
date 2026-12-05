"""Run the WM exec and callback paths with controlled display and exec endpoints."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.gfx2_host import main, run_host


def item(path, signature):
    source = (ROOT / path).read_text()
    start = source.index(signature)
    return source[start:source.index("\n}", start) + 2]


def verify(config):
    run_host("gfx2_session_handoff", ["sys/kern/exec/appslot.c"],
             {1: "unarmed child refused"}, cflags=["-Itests/support/fixtures/input_policy"], gc_sections=True)
    fixtures = ROOT / "tests/support/fixtures/gfx2"
    with tempfile.TemporaryDirectory() as temporary:
        tmp = Path(temporary)
        body = tmp / "wm.rs"
        handler = ROOT / "userland/gshell/src/handler.rs"
        body.write_text("\n".join([
            item("userland/gshell/src/lib.rs", "fn run_program("),
            item("userland/gshell/src/lib.rs", "pub(crate) fn after_exec("),
            item("userland/gshell/src/multiapp.rs", "fn fullscreen_restore_pending("),
            next(line for line in handler.read_text().splitlines() if line.startswith("const OWNER_EXIT_ABORTED")),
            item(handler, 'pub extern "C" fn gshell_gui_handler('),
        ]))
        core = "userland/lib/gfx/libos32gfx_core.c"
        suspend = tmp / "suspend.inc"
        suspend.write_text(item(core, "int libos32gfx_suspend(") + "\n" +
                           item(core, "void libos32gfx_detach("))
        obj = tmp / "suspend.o"
        subprocess.run(["gcc", "-c", "-D__cdecl=", "-Isdk/include", "-Isdk/include/os32",
                        "-Iuserland/lib/gfx", f'-DGFX2_SUSPEND_BODY="{suspend}"',
                        fixtures / "gfx2_wm_suspend.c", "-o", obj], cwd=ROOT, check=True)
        exe = tmp / "handoff"
        subprocess.run(["rustc", "--edition=2021", "-Awarnings",
                        fixtures / "gfx2_wm_handoff.rs", "-C", f"link-arg={obj}",
                        "-o", exe], env={**os.environ, "GFX2_WM_BODY": str(body)}, check=True)
        if subprocess.run([exe]).returncode:
            raise SystemExit("FAIL WM fullscreen reservation")


if __name__ == "__main__":
    main(lambda config: None, verify)
