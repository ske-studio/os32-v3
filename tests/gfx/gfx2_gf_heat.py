"""Check the GeForce thermal handoff and exercise the HAL with host services."""
from pathlib import Path
import re
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.gfx2_host import main, run_host


def verify(config):
    device = (ROOT / "sys/dev/video/geforce/geforce_module.c").read_text()
    device = re.sub(r"/\*.*?\*/|//[^\n]*", "", device, flags=re.S)
    if re.search(r"\b(gui_display_failed|appslot_\w+|abort_req)\b", device):
        raise SystemExit("FAIL direct heat handoff")
    consume = device.split("static void heat_stop_consume(void)", 1)[1].split("\n}", 1)[0]
    if not re.search(r"\bgfx_display_heat_stopped\s*\(", consume):
        raise SystemExit("FAIL missing heat handoff")

    core = (ROOT / "sys/hal/gfx/gfx_core.c").read_text()
    with tempfile.TemporaryDirectory() as tmp:
        body = Path(tmp) / "heat.inc"
        with body.open("w") as out:
            for name in ("static void notify_display_failure", "void gfx_display_heat_stopped"):
                start = core.index(name + "(")
                print(core[start:core.index("\n}", start) + 2], file=out)
        run_host("gfx2_gf_heat", [], {1: "heat handoff"},
                 cflags=[f'-DHEAT_BODY="{body}"'])


if __name__ == "__main__":
    main(lambda config: None, verify)
