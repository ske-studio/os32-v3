"""Exercise fixed PEGC DRAW through the public HAL on the modeled second window."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_pc98_bind import FLAGS, SOURCES
from tests.support.gfx2_host import main, run_host

PEGC_SOURCES = [
    "tests/support/fixtures/gfx2/pegc_measure.c",
    "sys/platform/pc98/video/pegc_draw.c", "sys/platform/pc98/video/pegc_v2.c",
    "sys/hal/gfx/sync/sync_bind.c", "sys/hal/gfx/sync/sync_gap.c",
    "sys/hal/gfx/sync/sync_storage.c", "sys/hal/gfx/sync/sync_write.c",
]

def verify(config):
    kernel = Path("sys/platform/pc98/kernel.c").read_text()
    boot = kernel[kernel.index("void platform_boot_finish(void)"):kernel.index('#include "kernel_gfx_config.inc"')]
    shell = kernel[kernel.index("static void pc98_shell_loading("):kernel.index("static void pc98_shell_result(")]
    loop = Path("sys/kern/init/shell_loop.c").read_text()
    shell += loop[loop.index("static void shell_display_release("):loop.index("static void shell_stop(")]
    with tempfile.TemporaryDirectory() as tmp:
        Path(tmp, "boot_callbacks.inc").write_text(boot + shell)
        run_host("pc98_boot_display", [], {1: "boot display order"},
                 gc_sections=True, cflags=["-D__cdecl=", f"-I{tmp}"])
    run_host("pegc_measure", ["sys/hal/gfx/v2/palette_state.c"],
             {1: "PEGC sync", 5: "24kHz hardware decline"}, gc_sections=True,
             cflags=["-D__cdecl=", "-DTEST_BOOT_SYNC"], capture_stdout=True)
    run_host("gfx2_pegc_draw", [*SOURCES, *PEGC_SOURCES],
               {1: "PEGC enter", 2: "PEGC first bind", 3: "unexpected hardware access",
                5: "PEGC submit", 6: "PEGC partial pixels", 7: "PEGC missing window",
                8: "PEGC RGB888 DAC", 9: "PEGC leave", 10: "PEGC display caps",
                11: "PEGC fixed mode or DRAW role", 12: "PEGC fixed EDID",
                13: "PEGC initial DAC", 14: "PEGC window copy",
                15: "PEGC sparse MONO", 16: "PEGC keyed COPY",
                17: "PEGC overlapping COPY", 18: "PEGC DRAW to surface",
                19: "SHADOW raw present"},
               gc_sections=True, cflags=[*FLAGS, "-DMODE_LAYERS", "-Wl,--wrap=layer_reeval", "-DPEGC_HOST_DRAW", "-Wl,--wrap=gfxsync_write_rows"])


if __name__ == "__main__":
    main(lambda config: None, verify)
