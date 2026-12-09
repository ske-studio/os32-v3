"""Compare PC-98 planar flips and PEGC mode/present/restore in both images."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import run_host
from tests.support.media import Failure, main


def verify(config):
    traces = []
    for flags in ([], ["-DKDEBUG_MEASURE"]):
        planar_flags = [*flags, "-DGFX_MEASURE_DIAG"] if flags else []
        run_host("planar_measure", ["sys/platform/pc98/video/gfx_vram.c",
                                    "sys/hal/gfx/gfx_dirty.c"], {
            1: "planar pixels, history flip or commit",
            2: "planar diagnostic counters",
            3: "planar production counted",
            4: "planar transfer rectangle, page or bytes",
        }, gc_sections=True, cflags=["-D__cdecl=", *planar_flags])
        traces.append(run_host("pegc_measure", ["sys/hal/gfx/v2/palette_state.c"], {
            1: "PEGC mode, pixels or restoration",
            2: "PEGC diagnostic observations",
            3: "PEGC production counted or sampled",
            4: "PEGC stripes or window preference",
        }, gc_sections=True, cflags=["-D__cdecl=", *flags], capture_stdout=True))
    if traces[0] != traces[1]:
        raise Failure("different PEGC functional port sequences")


if __name__ == "__main__":
    main(lambda config: None, verify)
