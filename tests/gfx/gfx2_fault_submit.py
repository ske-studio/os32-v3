"""Inject faults in the push reservation and the internal READBACK DMA wait."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, run_host
from tests.support.media import main

GF = "sys/dev/video/geforce/"
SOURCES = [*BACKING_SOURCES, "tests/support/fixtures/gfx2/gfx2_fault_device.c",
           *(GF + name + ".c" for name in (
               "gf_v2_life", "gf_v2_fence", "command_platform", "push", "accel_surface", "accel_fill", "accel_copy",
               "accel_ifc", "accel_mono", "accel_rop", "accel_rop3", "accel_scale",
               "accel_transfer", "accel_m2mf", "vram_view"))]
ERRORS = {10: "device setup", 11: "target packet boundary", 12: "unexpected fence or surface",
          13: "M2MF wait before copyout", 14: "public zero fence quarantine",
          15: "fault retained reservation", 16: "unconfirmed stop allowed backing reallocation",
          21: "held AS released at exit"}


def verify(config):
    source = Path("sys/kern/exec/exec_finish.inc").read_text()
    start = source.index("static void exec_teardown_app(AppSlot *a)")
    end = source.index("\n}", start) + 2
    with tempfile.TemporaryDirectory() as tmp:
        body = Path(tmp) / "teardown.inc"
        body.write_text(source[start:end])
        try:
            run_host("gfx2_fault_submit", [*SOURCES, "sys/hal/gfx/v2/owner_release.c"], ERRORS,
                     gc_sections=True, cflags=[f'-DGFX2_TEARDOWN_BODY="{body}"'])
        except SystemExit as exc:
            if str(exc) != "FAIL held AS released at exit":
                raise
            print("EXPECTED RED D3-D/D8: unconfirmed DMA stop retains VRAM and staging, exit releases AS")


if __name__ == "__main__":
    main(lambda config: None, verify)
