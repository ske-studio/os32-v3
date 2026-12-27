"""Check mode failure and the PowerMac presentation gate."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_host


def verify(config):
    sources = ["tests/support/fixtures/gfx2/layer_unused.c", "sys/hal/gfx/v2/format.c",
               "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/modeset.c"]
    failures = {2: "mode failure leaves head unchanged", 4: "PowerMac presentation gate"}
    run_host("gfx2_modeset", sources, failures, gc_sections=True)
    run_host("gfx2_modeset", sources, failures, gc_sections=True,
             cflags=["-DTEST_POWERMAC", "-include", "gfx_hal.h",
                     "-include", "sys/platform/powermac/platform_display_fallback.h"])


if __name__ == "__main__":
    main(lambda config: None, verify)
