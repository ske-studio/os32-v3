"""Exercise the Cirrus module callbacks on the PC-98 session and bind path."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_pc98_bind import FLAGS, SOURCES
from tests.support.gfx2_host import main, run_host

DEVICE = "sys/dev/video/cirrus/"
PRODUCT = [*SOURCES, *(DEVICE + name for name in
           ("cirrus_body.c", "backend_cirrus.c", "cirrus_draw.c", "wab_cirrus.c"))]
OPTIONS = [*FLAGS, "-DOS32_CIRRUS_MODULE", "-Wl,--wrap=pc98_host_window",
           "-Wl,--wrap=pc98_host_physical"]
OBSERVATIONS = {
    1: "Cirrus enter", 2: "Cirrus first bind", 3: "unexpected I/O",
    4: "Cirrus partial pixels", 5: "Cirrus native BLT", 7: "Cirrus initial DAC",
    8: "Cirrus rebind", 9: "Cirrus idle failure", 10: "Cirrus fixed mode",
    11: "Cirrus palette", 13: "Cirrus window copy", 15: "Cirrus sparse MONO",
    16: "Cirrus keyed COPY", 17: "Cirrus overlapping COPY", 18: "Cirrus DRAW to RAM",
    19: "Cirrus parent restoration", 20: "Cirrus init failure",
}


def verify(config):
    failures = []
    for case in range(5):
        try:
            run_host("gfx2_cirrus_draw", PRODUCT, OBSERVATIONS, gc_sections=True,
                     cflags=[*OPTIONS, f"-DCIRRUS_CASE={case}"])
        except SystemExit as exc:
            failures.append(f"case {case}: {exc}")
            if str(exc) != "FAIL Cirrus init failure":
                break
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main(lambda config: None, verify)
