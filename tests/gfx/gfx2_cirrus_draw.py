"""Exercise the Cirrus module callbacks on the PC-98 session and bind path."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_pc98_bind import FLAGS, SOURCES
from tests.support.gfx2_host import main, run_cases, settle

DEVICE = "sys/dev/video/cirrus/"
PRODUCT = [*SOURCES, "sys/platform/pc98/video/cirrus/wab_glue_xe10.c", *(DEVICE + name for name in
           ("cirrus_body.c", "backend_cirrus.c", "cirrus_draw.c", "wab_cirrus.c"))]
OPTIONS = [*FLAGS, "-Wl,--wrap=gfx2_surf_alias,--wrap=cirrus_draw_release", "-Wl,--wrap=pc98_host_out", "-DMODE_LAYERS", "-Wl,--wrap=layer_reeval", "-DOS32_CIRRUS_MODULE", "-Wl,--wrap=pc98_host_window",
           "-Wl,--wrap=pc98_host_physical"]
OBSERVATIONS = {
    1: "Cirrus enter", 2: "Cirrus first bind", 3: "unexpected I/O",
    4: "Cirrus partial pixels", 5: "Cirrus native BLT", 7: "Cirrus initial DAC",
    8: "Cirrus rebind", 9: "Cirrus idle failure", 10: "Cirrus fixed mode",
    11: "Cirrus palette", 13: "Cirrus window copy", 15: "Cirrus sparse MONO",
    16: "Cirrus keyed COPY", 17: "Cirrus overlapping COPY", 18: "Cirrus DRAW to RAM",
    21: "Cirrus relay",
    19: "Cirrus parent restoration", 20: "Cirrus init failure",
}


def verify(config):
    cases = [(PRODUCT, OPTIONS, [f"-DCIRRUS_CASE={case}"]) for case in range(8)]
    failures = []
    for case, result in enumerate(run_cases("gfx2_cirrus_draw", cases, gc_sections=True)):
        try:
            settle(result, OBSERVATIONS)
        except SystemExit as exc:
            failures.append(f"case {case}: {exc}")
            if str(exc) != "FAIL Cirrus init failure":
                break
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main(lambda config: None, verify)
