"""Check reserved capabilities against each platform's resident provider table."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_host


def verify(config):
    sources = ["sys/hal/gfx/provider.c", "sys/hal/gfx/v2/reserved_caps.c"]
    flags = ["-D__cdecl=", "-fdata-sections", "-Itests/support/fixtures/input_policy"]
    if config == "powermac":
        sources.append("sys/platform/powermac/display_provider.c")
        flags.extend(["-DTEST_OF", "-Itests/support/fixtures/gfx2/of_host",
                      "-Isys/platform/powermac", "-Isys/arch/ppc",
                      "-Isys/arch/ppc/boot", "-DKBOOT_SH=1",
                      "-include", "tests/support/fixtures/gfx2/of_io.h"])
    else:
        sources.append("sys/platform/pc98/gfx_selector.c")
        flags.append("-DKDEBUG_MEASURE")
    run_host("gfx2_reserved_3d", sources,
             {1: "PC98 reserved caps", 2: "PEGC reserved caps", 3: "Cirrus reserved caps",
              4: "Trident reserved caps", 5: "GeForce reserved caps", 6: "OF reserved caps"},
             gc_sections=True, cflags=flags)


if __name__ == "__main__":
    main(lambda config: None, verify)
