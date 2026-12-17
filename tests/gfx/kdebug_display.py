"""Check G7 query availability and real Trident command accounting in both images."""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.input_kbd_diag import verify as verify_keyboard
from tests.support.gfx2_host import run_host
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify_probe_build(measure):
    flags = ["gcc", "-E", "-P", "-I.", "-Isdk/include/os32"]
    if measure:
        flags.append("-DKDEBUG_MEASURE")
    for source in ("ppc/dispprb", "ppc/gfx2prob", "diag/hal_test"):
        probe = subprocess.check_output([*flags, f"userland/{source}.c"], text=True)
        query = r"->\s*kdebug_call\s*\(\s*0x47585354U"
        if bool(re.search(query, probe)) != measure:
            raise Failure(f"{source} stats observation")
        if source == "ppc/dispprb":
            # Only the scroll measurement is gated. Input deadlines also use the clock.
            scroll = probe.partition("static int present_probe(")[2]
            if not scroll or len(re.findall(r"->\s*get_tick\s*\(", scroll)) != (2 if measure else 0):
                raise Failure("scroll probe clock reads")
    geforce = Path("sys/dev/video/geforce")
    flags.extend(include_flags(Path.cwd()))
    for source in ("feature5_service", "therm", "tile"):
        service = subprocess.check_output([*flags, "-DGF_PRODUCTION_MODULE", "-DGF_PRODUCTION",
                                          str(geforce / f"{source}.c")], text=True)
        if ("->poll_source" in service) != measure:
            raise Failure(f"GeForce {source} diagnostic label")
        if source == "tile":
            continue
        if source == "therm" and bool(re.search(r"->\s*fan_off\s*=(?!=)", service)) != measure:
            raise Failure("GeForce fan log suppression write")
        logs = ("clock",) if source == "feature5_service" else ("therm", "fan")
        for name in logs:
            if (f"[gf5] {name} off" in service) != measure:
                raise Failure(f"GeForce {name} failure log")
    module = subprocess.check_output([*flags, "-DOS32_GEFORCE_MODULE",
                                      str(geforce / "backend_geforce.c")], text=True)
    for stage in ("poll", "transfer"):
        if (f"[gf4] present fail stage={stage}" in module) != measure:
            raise Failure(f"GeForce {stage} observation")


def verify_gdi_build(measure):
    with tempfile.TemporaryDirectory() as tmp:
        expanded = Path(tmp) / "gdi.rs"
        cmd = ["cargo", "rustc", "--offline", "--release", "-p", "gdi_test"]
        if measure:
            cmd.extend(["--features", "kdebug-measure"])
        subprocess.run([*cmd, "--", "-Zunpretty=expanded", "-o", expanded],
                       cwd="userland/rust", check=True,
                       env={**os.environ, "OS32_SDK_TARGET": "x86-pc98"})
        if bool(re.search(r"\.kdebug_call\s*\)\s*\(\s*GFX_STATS_QUERY", expanded.read_text())) != measure:
            raise Failure("gdi_test stats observation")


def verify(config):
    def query(path):
        match = re.search(r"GFX_STATS_QUERY[^\n]*?(0x[\da-fA-F]+)", Path(path).read_text())
        return int(match[1], 16) if match else None
    if not (query("sys/include/gfx_measure_wire.h") ==
            query("sdk/rust/os32api/src/gui/types.rs") == 0x47585354):
        raise Failure("stats query wire number")

    for measure in (False, True):
        verify_probe_build(measure)
    for measure in (False, True):
        verify_gdi_build(measure)
    verify_keyboard(config)
    sources = ["sys/kern/module/kdebug_call.c", "sys/hal/gfx/v2/draw_dirty.c",
               "sys/hal/gfx/gfx_core.c", "sys/dev/video/trident/accel.c",
               "sys/dev/video/trident/regs.c", "tests/support/fixtures/gfx2/trident_device_fake.c"]
    errors = {1: "NULL display query", 2: "diagnostic display snapshot",
              3: "unavailable display snapshot", 4: "Trident MMIO sequence",
              5: "Trident accounting", 6: "PowerMac loader state",
              7: "Trident GE timeout after reset", 8: "Trident GE poll and reset outcomes",
              9: "stats query contract", 10: "empty commit", 11: "full commit",
              12: "split commit", 13: "partial commit", 14: "failed second run"}
    for measure, loader in ((0, 0), (0, 1), (1, 1)):
        flags = ["-D__cdecl=", f"-DEXPECT_MEASURE={measure}", f"-DPM_LOAD_KDEBUG={loader}"]
        if measure:
            flags.append("-DKDEBUG_MEASURE")
        run_host("kdebug_display", sources, errors, gc_sections=True, cflags=flags)


if __name__ == "__main__":
    main(lambda config: None, verify)
