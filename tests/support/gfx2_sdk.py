"""Link SDK callers to the two host display models and the product HAL."""
import os
from pathlib import Path

from tests.gfx import gfx2_of_session as of, gfx2_pc98_bind as pc
from tests.support.gfx2_host import run_host


def display_check(config, fixture, sdk, *, extra=(), cflags=()):
    flags = ["-isystem", str(Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) /
                             "i386-elf/include")]
    if config == "pc98":
        units = list(pc.SOURCES)
        flags.extend(pc.FLAGS)
    else:
        # The OF model supplies its own shim. Replace its session test entry.
        units = of.SOURCES[1:]
        units.extend(p for p in pc.SOURCES if str(p).startswith("sys/hal/gfx/v2/")
                     and p.name != "v1_shim.c" and str(p) not in of.SOURCES)
        flags.extend([*of.FLAGS, "-DSDK_OF"])
    units.extend(extra)
    flags.extend(cflags)
    units.extend(f"userland/lib/gfx/v2/{name}.c" for name in sdk)
    if "mpeg_iq" in sdk:
        units.append("userland/lib/gfx/v2/x86/mpeg_iq_fast.c")
    for name in ("copy_caller_bytes", "copy_to_caller", "check_caller_read_range",
                 "check_caller_write_range"):
        flags.append("-Wl,--wrap=" + name)
    run_host(fixture, units, {}, gc_sections=True, cflags=flags)
