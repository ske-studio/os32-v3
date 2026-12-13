"""Run the real GUI client on both 32-bit byte orders."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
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
        shutil.copy(ROOT / "tests/support/fixtures/gfx2/gui_client.rs", gui / "src")
        with (gui / "src/lib.rs").open("a") as out:
            out.write("\nmod gui_client;\n")
        env = os.environ.copy()
        env.pop("CARGO_MAKEFLAGS", None)
        subprocess.run(["cargo", "build", "--offline", "--release", "-Zjson-target-spec",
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
                        rust, "-lgcc", "-o", work / "probe"], check=True)
        result = subprocess.run(["qemu-ppc" if ppc else "qemu-i386", work / "probe"], timeout=30)
        if result.returncode:
            raise Failure(f"GUI client failed rc={result.returncode}")


if __name__ == "__main__":
    main(lambda config: None, verify)
