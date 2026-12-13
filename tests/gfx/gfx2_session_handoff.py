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
            item("userland/gshell/src/lib.rs", "fn restore_screen("),
            item("userland/gshell/src/lib.rs", "pub(crate) fn after_exec("),
            item("userland/gshell/src/multiapp.rs", "fn fullscreen_restore_pending("),
            next(line for line in handler.read_text().splitlines() if line.startswith("const OWNER_EXIT_ABORTED")),
            item(handler, 'pub extern "C" fn gshell_gui_handler('),
        ]))
        wm = "userland/gshell/src/wm.rs"
        (tmp / "present.rs").write_text(item(wm, "pub fn queue_present(") + "\n" +
                                        item(wm, "pub fn flush_present("))
        obj = tmp / "suspend.o"
        subprocess.run(["gcc", "-c",
                        fixtures / "gfx2_wm_suspend.c", "-o", obj], cwd=ROOT, check=True)
        exe = tmp / "handoff"
        subprocess.run(["rustc", "--edition=2021", "-Awarnings",
                        fixtures / "gfx2_wm_handoff.rs", "-C", f"link-arg={obj}",
                        "-o", exe], env={**os.environ, "GFX2_WM_BODY": str(body),
                                       "GFX2_PRESENT": str(tmp / "present.rs")}, check=True)
        if any(subprocess.run([exe, scenario]).returncode for scenario in ("normal", "fault")):
            raise SystemExit("FAIL WM fullscreen reservation")


if __name__ == "__main__":
    main(lambda config: None, verify)
