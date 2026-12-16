"""Run the real GUI client on both 32-bit byte orders."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.ops.kernel_includes import include_flags
from tests.support.media import Failure, main


def verify(config):
    ppc = config == "powermac"
    arch = "powerpc" if ppc else "i386"
    target = ("powerpc" if ppc else "i686") + "-os32-none"
    cross = Path(os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")
                 if ppc else os.environ["CROSS_DIR"])
    cc = cross / "bin" / (arch + "-elf-gcc")
    flags = ["-mcpu=750", "-mhard-float", "-mcall-sysv", "-mno-eabi", "-msdata=none", "-D__PPC__"] if ppc else ["-march=i386"]
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        gui = work / "userland/rust/libos32gui"
        shutil.copytree(ROOT / "userland/rust/libos32gui/src", gui / "src")
        for path in ("sdk", "userland/lib"):
            (work / path).symlink_to(ROOT / path)
        shutil.copy(ROOT / "userland/rust/libos32gui/Cargo.toml", gui)
        with (gui / "src/lib.rs").open("a") as out:
            out.write("\nmod gui_client;\n")
        env = os.environ.copy()
        env.pop("CARGO_MAKEFLAGS", None)
        gx = [f"userland/lib/gfx/v2/{name}.c" for name in
              ("context", "exclusive", "surface", "transfer", "color", "queue", "fallback", "band", "extended")]
        platform = ["-Isys/platform/powermac", "-Isys/arch/ppc"] if ppc else ["-Isys/platform/pc98", "-Isys/arch/x86"]
        pixels = ["-std=gnu11", "-ffreestanding", "-O2", "-ffunction-sections", "-D__cdecl=",
                  "-I.", "-Isys/hal/gfx/v2", *platform, *include_flags(ROOT),
                  "tests/support/fixtures/gfx2/gui_pixels.c", "sys/hal/gfx/v2/format.c", *gx]
        caller = ["-std=gnu11", "-ffreestanding", "-D__cdecl=", "-I.", *platform,
                  *include_flags(ROOT), "tests/support/fixtures/gfx2/gui_client.c"]
        for fixture, sources in (("gui_client", caller), ("gui_pixels", pixels)):
            shutil.copy(ROOT / f"tests/support/fixtures/gfx2/{fixture}.rs", gui / "src/gui_client.rs")
            subprocess.run(["cargo", "build", "--release", "-Zjson-target-spec",
                            "-Zbuild-std=core,alloc", "-Zbuild-std-features=compiler-builtins-mem",
                            "--manifest-path", gui / "Cargo.toml", "--target", ROOT / "sdk/rust" / (target + ".json")],
                           env=dict(env, CARGO_TARGET_DIR=str(gui / "target"),
                                    PATH=str(cc.parent) + os.pathsep + os.environ["PATH"],
                                    OS32_SDK_TARGET="ppc-powermac" if ppc else "x86-pc98",
                                    OS32_SOURCE_ROOT=str(ROOT), OS32_PPC_RESIDENT=str(int(ppc)),
                                    RUSTC_WRAPPER=str(ROOT / "sdk/rustc_stamp.py")), check=True)
            rust = gui / "target" / target / "release/liblibos32gui.a"
            subprocess.run([cc, *flags, "-nostdlib", "-Wl,--gc-sections", "-Wl,-e,_start",
                            ROOT / "tests/support/fixtures/input_policy/entry.S",
                            *sources, rust, "-lgcc", "-o", work / "probe"], check=True)
            result = subprocess.run(["qemu-ppc" if ppc else "qemu-i386", work / "probe"], timeout=30)
            if result.returncode:
                raise Failure(f"GUI client failed rc={result.returncode}")


if __name__ == "__main__":
    main(lambda config: None, verify)
