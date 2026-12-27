"""Exercise resident display policy with an inactive graphics device."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_host
from tests.support.link_symbols import symbols
from tests.support.media import Failure, make, ppc_output
from tests.support.product import flags, recipes


def verify_object_boundary(config):
    objects, _ = recipes(config)
    hal = [obj for obj, (source, _) in objects.items() if source.startswith("sys/hal/gfx/")]
    devices = [obj for obj, (source, _) in objects.items()
               if source.startswith(("sys/dev/video/", "sys/platform/pc98/video/"))]
    if not hal or not devices:
        raise OSError(f"{config} missing display object evidence")
    # Rebuild here so an after_build mutation also reaches the object audit.
    # The PowerMac root builds GX (including HAL format.c) in its own user tree.
    user_out = [f"PPC_USER_OUT={ppc_output(config)}/user"] if config == "powermac" else []
    make(*flags(config), *user_out, *hal, *devices)
    # These are the static planar fallback entry points also supplied by PowerMac.
    planar_contract = {"gfx_planar_present_dirty", "gfx_planar_present_raster"}
    fallback = {
        "pc98": ("sys/platform/pc98/video/backend_pc98.c", "gfx_backend_pc98"),
        "powermac": ("sys/dev/video/of_fb/backend_of_fb.c", "gfx_backend_of_fb"),
    }
    definitions = {}
    for obj in devices:
        source = objects[obj][0]
        for name, kind in symbols(obj).items():
            if kind in ("T", "W") and source == "sys/platform/pc98/video/gfx_vram.c" and name in planar_contract:
                continue
            if kind in ("T", "W", "D", "B"):
                definitions.setdefault(name, set()).add(source)
    for obj in hal:
        for name, kind in symbols(obj).items():
            if kind in ("U", "w", "v"):
                for source in definitions.get(name, ()):
                    if (objects[obj][0] not in ("sys/hal/gfx/gfx_core.c", "sys/hal/gfx/provider.c") or
                            (source, name) != fallback[config]):
                        raise Failure(f"{config} display HAL device reference: {obj} -> {name} ({source})")
    print(f"{config} display object boundary: {len(hal)} HAL objects, {len(devices)} device objects")


def verify(config):
    verify_object_boundary(config)
    if config == "powermac":
        run_host("of_start", ["sys/hal/gfx/provider.c", "sys/platform/powermac/display_provider.c"],
                 {1: "unsupported start", 2: "OF packed start", 3: "OF palette status and update order"}, gc_sections=True,
                 cflags=["-D__cdecl=", "-fdata-sections", "-Itests/support/fixtures/input_policy",
                         "-Itests/support/fixtures/gfx2/of_host",
                         "-Isys/platform/powermac", "-Isys/arch/ppc", "-Isys/arch/ppc/boot", "-DKBOOT_SH=1",
                         "-include", "tests/support/fixtures/gfx2/of_io.h"])
        return
    run_host("gfx_provider_boundary", ["sys/hal/gfx/provider.c", "sys/platform/pc98/gfx_selector.c", "sys/kern/exec/appslot.c",
                                       "sys/kern/ver_format.c", "sys/kern/kstring_c.c"],
               {1: "planar capacity", 2: "short plane", 3: "packed capacity",
                4: "inactive foreground poll", 5: "owner exit", 6: "font unavailable",
                7: "prepare started display", 8: "selected mode start sequence", 9: "provider enumeration",
                10: "PEGC GUI target", 11: "unresolved Cirrus GUI target",
                12: "active Cirrus", 13: "saved Cirrus GUI target",
                14: "PEGC after auto Cirrus probe failure",
                15: "98 after explicit Cirrus probe failure",
                16: "98 after Cirrus init failure"},
               gc_sections=True, cflags=["-DKDEBUG_MEASURE", "-D__cdecl=", "-fdata-sections", "-Itests/support/fixtures/input_policy"])
    run_host("pc98_planar_start", [], {1: "planar page order", 2: "planar clear length"},
             gc_sections=True, cflags=["-D__cdecl="])


if __name__ == "__main__":
    main(lambda config: None, verify)
