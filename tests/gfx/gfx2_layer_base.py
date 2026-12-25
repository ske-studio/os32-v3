"""Exercise layer storage and ownership with real HAL bindings."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_draw_backing import UNITS
from tests.support.gfx2_host import main, run_cases, settle


def verify(config, completion=False):
    flags = ["-DCASE=2", "-DOF_FIXTURE=0", "-Wl,--wrap=layer_head_new,--wrap=gfx2_dirty_alloc", "-D__cdecl=",
             "-fdata-sections", "-Itests/support/fixtures/input_policy"]
    if completion:
        flags.append("-DCOMPLETION")
    cases = [(UNITS, flags, [])]
    if not completion:
        cases.extend((UNITS, flags, [f"-DSCENARIO={case}"]) for case in range(6))
    for result in run_cases("gfx2_layer_base", cases, gc_sections=True):
        settle(result, {1: "layer lifetime"})


if __name__ == "__main__":
    main(lambda config: None, verify)
