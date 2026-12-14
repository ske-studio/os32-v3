"""Exercise C15 quarantine and X1 teardown of an address space with a live lock."""
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.gfx2_host import BACKING_SOURCES, run_host
from tests.support.media import main


def teardown_body():
    # X1 is static inside the exec module. Compile the full candidate function
    # with its real AppSlot/addrspace types and simulated non-graphics services.
    source = (ROOT / "sys/kern/exec/exec_finish.inc").read_text()
    start = source.index("static struct addrspace *held_exits;")
    end = source.index("/* V86", start)
    park = source[source.index("static struct {", end):
                  source.index("static void exec_restore_context", end)]
    schedule = (ROOT / "sys/kern/exec/exec_schedule.inc").read_text()
    kill = schedule[schedule.index("static void exec_kill_on_master"):
                    schedule.index("i32 exec_kill(i32 app_id)")]
    return source[start:end] + park + kill


def verify(config):
    owner_release = "sys/hal/gfx/v2/owner_release.c"
    run_host("gfx2_owner_release", [owner_release, "sys/hal/gfx/v2/a0_weak.c"],
             {1: "teardown quarantines a busy backing"}, gc_sections=True)
    with tempfile.TemporaryDirectory() as directory:
        body = Path(directory) / "teardown.inc"
        body.write_text(teardown_body())
        run_host("gfx2_backing", [*BACKING_SOURCES, owner_release, "sys/kern/exec/shell_service.c",
                                  "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_present.c",
                                  "sys/hal/gfx/v2/cursor_blend.c"],
                 {9: "NULL layers registration", 15: "shell retire releases WM surfaces", 13: "exit releases locked pages", 14: "failed unmap retains AS until master retry"},
                 gc_sections=True, cflags=[f'-DGFX2_TEARDOWN_BODY="{body}"'])


if __name__ == "__main__":
    main(lambda config: None, verify)
