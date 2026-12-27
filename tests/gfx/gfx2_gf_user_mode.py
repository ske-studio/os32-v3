"""Run the user command and DRAW library against the GeForce display model."""
import os
from pathlib import Path
import sys
import subprocess
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gf_display import UNITS
from tests.support.gfx2_host import main, run_cases, settle


def verify_cli(cross):
    # Use newlib formatting for requested(), save() and the saved row marker.
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "cli"
        subprocess.run([cross / "bin/i386-elf-gcc", "-march=i386", "-O2", "-std=gnu11", "-nostdlib",
                        "-D__cdecl=", "-I.", "-Isys/include",
                        "-Isys/arch/x86", "-Isys/platform/pc98", "-Isdk/include",
                        "-Isdk/include/os32", "-Wl,-e,cli_start",
                        "tests/support/fixtures/gfx2/gfxmodes_cli.c", "userland/system/gfxmodes.c",
                        "userland/lib/gfx/v2/modekey.c",
                        "tests/support/fixtures/utils/runtime.c", "-lc", "-lgcc", "-o", exe], check=True)
        for cmd, want in [
            ('0 monitor', '0* VGA    range unknown: 640x480@60 only\n'
                          '1  DVI-I  KH245V  1920x1080  60Hz  30-83kHz  48-76Hz  170MHz  (EDID)\n'
                          '2  TV     no EDID\nrc 0 writes 0'),
            ('0 monitor 30-81 56-76 110', 'range [30-81 56-76 110]'),
            ('0 monitor 30-81 56-76', 'rc 2 writes 0'),
            ('0 monitor 30-81 76-56 110', 'rc 2 writes 0'),
            ('0 monitor none', 'range [  ]'),
            ('3 monitor 30-81 56-76 110', 'range [30-81 50-70 ]\ngfxmode: monitor range not saved; no range is declared\nrc 1 writes 3'),
            ('0 test 800x600 16 60', 'selected mode 8'),
            ('0 set 16', 'rc 0 writes 1 key [640x480-16bpp@60]'),
            ('0 set 640x480', 'rc 0 writes 1 key [640x480-8bpp@60]'),
            ('0 set 640x480 32', 'rc 0 writes 1 key [640x480-32bpp]'),
            ('0 set 640x480 16 60', 'rc 0 writes 1 key [640x480-16bpp@60]'),
            ('0 set 800x600 16', 'rc 0 writes 1 key [800x600-16bpp@60]'),
            ('0 set 1024x768 16', 'rc 1 writes 0'),
            ('0 set 640x480 16 75', 'rc 1 writes 0'),
            ('0 set 640x480 24', 'rc 1 writes 0'),
            ('0 set default', 'rc 0 writes 1 key []'),
            ('-1 set 8', 'could not save (-1)'),
            ('1023 set default', 'could not save (1023)'),
            ('0 list', '+= 2  640x480  16bit')
        ]:
            out = subprocess.check_output(["qemu-i386", exe, *cmd.split()], text=True, timeout=5)
            if want not in out or "live 0" not in out or ("rc 1" in out and "saved" in out and "not saved" not in out):
                raise SystemExit(f"FAIL GF user mode {cmd}: {out}")


def verify(config):
    cross = Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross"))
    headers = cross / "i386-elf/include"
    verify_cli(cross)
    flags = ["-DRECOVERY=5", "-DCASE=2", "-DOF_FIXTURE=0", "-D__cdecl=",
             "-DOS32_GEFORCE_MODULE", "-Wl,-e,user_start",
             "-Wl,--wrap=pgalloc_alloc_n_owner,--wrap=pgalloc_free_n_owner",
             "-fdata-sections", "-Itests/support/fixtures/input_policy",
             "-U_FORTIFY_SOURCE", "-isystem", str(headers)]
    units = [*UNITS, "userland/system/gfxmodes.c", "sys/hal/gfx/v2/caps.c",
             *(f"userland/lib/gfx/v2/{name}.c" for name in
               ("modekey", "context", "draw_display", "exclusive", "band", "fallback", "queue", "surface", "transfer", "color"))]
    cases = [(units, flags, [f"-DDEPTH={depth}", f"-DEXHAUST={fail}", f"-DOUTCOME={code}"])
             for depth, fail, code in ((16, 0, 10), (32, 0, 11), (16, 1, 1), (16, 0, 12))]
    for result in run_cases("gfx2_gf_user_mode", cases, gc_sections=True):
        settle(result, {1: "GF user mode"})


if __name__ == "__main__":
    main(lambda config: None, verify)
