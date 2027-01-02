"""PC98_LEGACY §4. Exercise the real display gate and both planar banks."""
from pathlib import Path
import os
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_pc98_bind import FLAGS, UNITS
from tests.support.gfx2_host import main, run_cases, settle


def verify(config):
    units = [*UNITS, "sys/hal/gfx/pc98_display.c", "sys/platform/pc98/video/legacy_display.c"]
    units += ["userland/system/gfxdiag_legacy.c", "userland/lib/pc98/display.c"]
    units += [f"userland/lib/gfx/v2/{name}.c" for name in
              ("context", "modekey", "draw_display", "exclusive", "surface", "queue", "transfer", "color", "fallback", "band")]
    cross = os.environ.get("CROSS_DIR", "/home/hight/opt/cross")
    flags = [*FLAGS, "-isystem", cross + "/i386-elf/include", "-Isdk/include",
             "-DPC98_TWO_PAGES", "-Wl,--wrap=display_planar_plane",
             "-Wl,--wrap=pc98_host_out"]
    # A short BEGIN in the size mutant leaves the high byte of height uncopied.
    # Keep it zero so the height check cannot hide the missing size rejection.
    display_flags = [*flags, "-ftrivial-auto-var-init=zero"]
    cases = [(units, display_flags, [f"-DCHILD_MODE={mode}"]) for mode in (1, 2, 0)]
    cases.append((units, display_flags, ["-DCHILD_MODE=0", "-DLEGACY_STEP=1"]))
    cases.append((units, display_flags, ["-DCHILD_MODE=0", "-DLEGACY_TIMEOUT"]))
    cases.append((["userland/system/gfxdiag_legacy_nosys.c", "sys/kern/kstring_c.c"],
                  flags, ["-DCHILD_MODE=3"]))
    for result in run_cases("pc98_legacy", cases, gc_sections=True):
        settle(result, {1: "owner", 2: "begin", 3: "I/O", 4: "reject", 5: "mask",
                        6: "repair", 7: "origin", 8: "end", 9: "parent", 11: "present",
                        12: "heap", 13: "page", 14: "pixels", 15: "rows", 16: "NOSYS", 17: "timeout"})


if __name__ == "__main__":
    main(lambda config: None, verify)
