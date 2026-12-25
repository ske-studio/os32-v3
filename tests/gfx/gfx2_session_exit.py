"""Exercise the D8 exit paths with the product exec, WM and display session."""
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.gfx2_host import run_host
from tests.support.media import main


def function(source, signature):
    start = source.index(signature + "\n{")
    return source[start:source.index("\n}", start) + 2]


def verify(config):
    run_host("gfx2_session_exit", ["sys/hal/gfx/v2/owner_release.c", "sys/hal/gfx/v2/a0_weak.c"],
             {1: "failed unmap retains staging and AS"}, gc_sections=True)
    finish = (ROOT / "sys/kern/exec/exec_finish.inc").read_text()
    schedule = (ROOT / "sys/kern/exec/exec_schedule.inc").read_text()
    gfx = (ROOT / "sys/hal/gfx/gfx_core.c").read_text()
    gui = (ROOT / "sys/kern/gui.c").read_text()
    lease = (ROOT / "sys/kern/exec/lease.c").read_text()
    release = lease[lease.index("static int release_token("):]
    release = release[:release.index("\n}", release.index("int lease_revoke_all(")) + 2]
    # Compile the same private functions as exec.c, replacing only external
    # services and machine context changes with the fixture's observations.
    parked = finish[finish.index("static struct {"):finish.index("static void exec_restore_context")]
    with tempfile.TemporaryDirectory() as tmp:
        body = Path(tmp) / "exit.inc"
        body.write_text("\n".join([
            release,
            function((ROOT / "sys/hal/sound/snd2_stream.c").read_text(), "int snd2_owner_holds(int owner)"),
            function((ROOT / "sys/hal/sound/snd2_chip.c").read_text(), "int snd2_chip_owner_holds(int owner)"),
            function((ROOT / "sys/net/link_host_api.inc").read_text(), "int link_host_owner_holds(int owner)"),
            function((ROOT / "sys/kern/dev/device_host.c").read_text(), "int platform_host_owner_holds(int owner)"),
            function(schedule, "static int exec_owner_holds(int id)"),
            function(schedule, "i32 exec_app_state(i32 app_id)"),
            finish[finish.index("static struct addrspace *held_exits;"):
                   finish.index("/* V86 バッキング")],
            function(gui, "void gui_display_failed(void)"),
            function(gui, "void gui_owner_exit(int owner, int kind)"),
            function(gfx, "int gfx_exit_stop(int id, u32 gen)"),
            parked,
            function(finish, "static void exec_restore_context(int id)"),
            function(finish, "static void exec_notify_owned(int id, int kind, u32 exec_gen)"),
            function(finish, "static void exec_reclaim_owned(int id, int kind, u32 exec_gen)"),
            function(schedule, "static void exec_kill_on_master(int id, AppSlot *a)"),
            function(schedule, "static void exec_kill_one(int id)"),
            function(finish, "static void exec_finish(int id, int status, int kind)"),
        ]))
        run_host("gfx2_exec_exit", ["sys/hal/gfx/v2/session.c", "sys/hal/gfx/v2/owner_release.c", "sys/hal/gfx/v2/a0_weak.c"], {1: "exec display exit"},
                 gc_sections=True, cflags=["-D__cdecl=", f'-DGFX2_EXIT_BODY="{body}"'])


if __name__ == "__main__":
    main(lambda config: None, verify)
