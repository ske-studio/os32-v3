"""Observe raw pixels and ordinary surface creation through public HAL calls."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.gfx2_host import BACKING_SOURCES, layer_sources, run_host
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags

SOURCES = layer_sources([*BACKING_SOURCES, "tests/support/fixtures/gfx2/layer_unused.c",
                         "sys/hal/gfx/v2/palette_state.c", "sys/hal/gfx/palette.c",
           "sys/hal/gfx/v2/session.c", "sys/hal/gfx/v2/enum.c"])
POOL_ERRORS = {10: "SYSMEM format creation", 11: "SYSMEM pixel roundtrip", 12: "public format caps",
               13: "invalid format", 14: "unsupported pool format", 15: "exhausted VRAM"}


def verify(config):
    pc = config == "pc98"
    fixture = Path("tests/support/fixtures/gfx2")
    flags = ["-fdata-sections", "-Wl,--wrap=gfx2_heap_alloc"]
    units = [*SOURCES, "sys/hal/gfx/v2/caps.c", "tests/support/fixtures/input_policy/entry.S"]
    if pc:
        run_host("gfx2_pixel_ops", SOURCES, {2: "ROP3 truth table", 3: "pattern phase",
                 4: "raw keys and pitch", 5: "converted source and ROP4 mask",
                 6: "indexed destination tie", 7: "bilinear center and clip",
                 8: "final alpha quantization"}, gc_sections=True)
        run_host("gfx2_pixel_pool", [*units, fixture / "gfx2_pixel_gf_caps.c",
                 "sys/dev/video/geforce/gf_v2_tables.c"], POOL_ERRORS,
                 gc_sections=True, cflags=flags)
        return
    cc = Path(os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")) / "bin/powerpc-elf-gcc"
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / "probe"
        subprocess.run([cc, "-mcpu=750", "-msdata=none", "-D__PPC__", "-D__cdecl=",
                        "-ffreestanding", "-O2", "-nostdlib", "-ffunction-sections",
                        "-Wl,--gc-sections", *flags, "-I.", "-Isys/hal/gfx/v2",
                        "-Isys/platform/powermac", "-Isys/arch/ppc", *include_flags(ROOT),
                        fixture / "gfx2_pixel_pool.c", *units, "-lgcc", "-o", exe], check=True)
        rc = subprocess.run(["qemu-ppc", exe], timeout=30).returncode
        if rc:
            raise Failure("FAIL " + POOL_ERRORS.get(rc, f"probe exit {rc}"))


if __name__ == "__main__":
    main(lambda config: None, verify)
