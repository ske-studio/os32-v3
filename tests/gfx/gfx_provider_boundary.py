"""Exercise resident display policy with an inactive graphics device."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_host
from tests.support.link_symbols import symbols
from tests.support.media import Failure, make
from tests.support.product import flags, recipes


def verify_object_boundary(config):
    objects, _ = recipes(config)
    hal = [obj for obj, (source, _) in objects.items() if source.startswith("sys/hal/gfx/")]
    devices = [obj for obj, (source, _) in objects.items()
               if source.startswith(("sys/dev/video/", "sys/platform/pc98/video/"))]
    if not hal or not devices:
        raise OSError(f"{config} missing display object evidence")
    # Rebuild here so an after_build mutation also reaches the object audit.
    make(*flags(config), *hal, *devices)
    # These are the static planar fallback entry points also supplied by PowerMac.
    planar_contract = {"gfx_planar_present_dirty", "gfx_planar_present_raster"}
    functions = set()
    for obj in devices:
        names = {name for name, kind in symbols(obj).items() if kind in ("T", "W")}
        if objects[obj][0] == "sys/platform/pc98/video/gfx_vram.c":
            names -= planar_contract
        functions.update(names)
    for obj in hal:
        for name, kind in symbols(obj).items():
            if kind in ("U", "w") and name in functions:
                raise Failure(f"{config} display HAL device reference: {obj} -> {name}")
    print(f"{config} display object boundary: {len(hal)} HAL objects, {len(devices)} device objects")


def verify(config):
    verify_object_boundary(config)
    if config == "powermac":
        run_host("of_start", ["sys/platform/powermac/display_provider.c"],
                 {1: "unsupported start", 2: "OF packed start", 3: "OF palette status and update order"}, gc_sections=True,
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
