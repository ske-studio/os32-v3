"""子の leave で停止し、退出時に同じ親像を1回復元する。"""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_host


def verify(config):
    source = Path("sys/hal/gfx/gfx_core.c").read_text()
    leave = source[source.index("int gfx_leave_for("):source.index("i32 gfx_screen_owner(")]
    with tempfile.TemporaryDirectory() as tmp:
        body = Path(tmp) / "leave.inc"
        body.write_text(leave)
        run_host("gfx2_planar_parent", [
            "tests/support/fixtures/gfx2/layer_unused.c", "sys/hal/gfx/v2/format.c",
            "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/modeset.c", "sys/hal/gfx/v2/surface.c",
            "sys/hal/gfx/v2/display.c", "sys/hal/gfx/v2/session.c",
        ], {2: "parent leave boundary", 3: "child switch setup",
            4: "parent image before publication"},
            gc_sections=True, cflags=["-Wl,--wrap=gfx2_bind_draw", f'-DGFX2_LEAVE_BODY="{body}"'])


if __name__ == "__main__":
    main(lambda config: None, verify)
