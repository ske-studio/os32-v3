"""Exercise resident display policy with an inactive graphics device."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_host

def verify(config):
    if config == "powermac":
        run_host("of_start", ["sys/platform/powermac/display_provider.c"],
                 {1: "unsupported start", 2: "OF packed start"}, gc_sections=True,
                 cflags=["-D__cdecl=", "-fdata-sections", "-Itests/support/fixtures/input_policy",
                         "-Isys/platform/powermac", "-Isys/arch/ppc", "-Isys/arch/ppc/boot"])
        return
    run_host("gfx_provider_boundary", ["sys/platform/pc98/gfx_selector.c", "sys/kern/exec/appslot.c"],
               {1: "planar capacity", 2: "short plane", 3: "packed capacity",
                4: "inactive foreground poll", 5: "owner exit", 6: "font unavailable",
                7: "prepare started display", 8: "selected mode start sequence", 9: "provider enumeration"},
               gc_sections=True, cflags=["-DKDEBUG_MEASURE", "-D__cdecl=", "-fdata-sections", "-Itests/support/fixtures/input_policy"])
    run_host("pc98_planar_start", [], {1: "planar page order", 2: "planar clear length"},
             gc_sections=True, cflags=["-D__cdecl="])


if __name__ == "__main__":
    main(lambda config: None, verify)
