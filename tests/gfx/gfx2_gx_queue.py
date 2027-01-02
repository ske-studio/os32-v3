"""Exercise the shared SDK queue with delayed completion at the service boundary."""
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

SOURCES = ["tests/support/fixtures/input_policy/entry.S", *BACKING_SOURCES, "sys/hal/gfx/palette.c",
           *[f"sys/hal/gfx/v2/{name}.c" for name in ("session", "enum", "palette_state", "caps", "extended", "overlay", "video_snapshot", "video_caps", "video_ext", "video_plan", "video_upload", "video_blit", "video_sample")],
           *[f"userland/lib/gfx/v2/{name}.c" for name in
             ("context", "modekey", "draw_display", "exclusive", "band", "fallback", "queue", "surface", "transfer", "color")]]
ERRORS = {1: "open and caller identity", 2: "capacity flush and borrowed synchronization",
          3: "owned PUT and MONO bytes", 4: "prefix error and next synchronization",
          5: "keyed fallback after prefix", 6: "visible keyed copy uses HAL SW",
          7: "previous fence and single HW", 8: "unissued single and latest fence",
          9: "stop at failed prefix wait", 10: "stop at failed check or single",
          11: "stop at failed fallback", 12: "empty queue and stale caller"}


def verify_sdk(config, name, errors, sources=SOURCES):
    if config == "pc98":
        headers = Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) / "i386-elf/include"
        run_host(name, sources, errors, gc_sections=True,
                 cflags=("-U_FORTIFY_SOURCE", "-isystem", str(headers)))
        return
    cc = Path(os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")) / "bin/powerpc-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "probe"
        subprocess.run([cc, "-mcpu=750", "-msdata=none", "-D__PPC__", "-D__cdecl=",
                        "-std=gnu11", "-ffreestanding", "-O2", "-nostdlib", "-ffunction-sections",
                        "-Wl,--gc-sections", "-I.", "-Isys/hal/gfx/v2", "-Isys/platform/powermac", "-Isys/arch/ppc",
                        *include_flags(ROOT), f"tests/support/fixtures/gfx2/{name}.c",
                        *layer_sources(sources), "-lgcc", "-o", exe], check=True)
        rc = subprocess.run(["qemu-ppc", exe], timeout=30).returncode
        if rc:
            raise Failure("FAIL " + errors.get(rc, f"probe exit {rc}"))


if __name__ == "__main__":
    main(lambda config: None, lambda config: verify_sdk(config, "gfx2_gx_queue", ERRORS))
