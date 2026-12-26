"""Run the real WM wire handler on both 32-bit byte orders."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify(config, fixture="wm_bind", prepare=None):
    ppc = config == "powermac"
    arch = "powerpc" if ppc else "i386"
    target = ("powerpc" if ppc else "i686") + "-os32-none"
    cross = Path(os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")
                 if ppc else os.environ["CROSS_DIR"])
    cc = cross / "bin" / (arch + "-elf-gcc")
    flags = ["-mcpu=750", "-mhard-float", "-mcall-sysv", "-mno-eabi", "-msdata=none", "-D__PPC__"] if ppc else ["-march=i386"]
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        shell = work / "userland/gshell"
        shutil.copytree(ROOT / "userland/gshell/src", shell / "src")
        if prepare:
            prepare(shell / "src")
        for path in ("sdk", "sys", "userland/lib", "tools", "assets"):
            (work / path).symlink_to(ROOT / path)
        for name in ("Cargo.toml", "build.rs"):
            shutil.copy(ROOT / "userland/gshell" / name, shell)
        # The fixture supplies only the GX and external service tables.
        for name in ("wm_wire", fixture):
            shutil.copy(ROOT / f"tests/support/fixtures/gfx2/{name}.rs", shell / "src")
        with (shell / "src/gx.rs").open("a") as out:
            out.write(f'\n#[path = "{fixture}.rs"] mod {fixture};\n')
        target_dir = Path(os.environ.get("OS32_CHECK_CARGO_DIR", shell / "target"))
        subprocess.run(["cargo", "build", "--release", "-Zjson-target-spec",
                        "-Zbuild-std=core,alloc", "-Zbuild-std-features=compiler-builtins-mem",
                        "--manifest-path", shell / "Cargo.toml", "--target", ROOT / "sdk/rust" / (target + ".json")],
                       env=dict(os.environ, CARGO_TARGET_DIR=str(target_dir),
                                PATH=str(cc.parent) + os.pathsep + os.environ["PATH"],
                                OS32_SDK_TARGET="ppc-powermac" if ppc else "x86-pc98",
                                OS32_SOURCE_ROOT=str(ROOT), OS32_PPC_RESIDENT=str(int(ppc)),
                                RUSTC_WRAPPER=str(ROOT / "sdk/rustc_stamp.py")), check=True)
        rust = target_dir / target / "release/libgshell.a"
        includes = include_flags(ROOT)
        if ppc:
            includes = [p.replace("/arch/x86", "/arch/ppc").replace("/platform/pc98", "/platform/powermac")
                        for p in includes]
        subprocess.run([cc, *flags, *includes, "-D__cdecl=", "-ffunction-sections", "-Os", "-ffreestanding", "-nostdlib", "-Wl,--gc-sections",
                        "-Wl,-e,_start", ROOT / "tests/support/fixtures/input_policy/entry.S",
                        ROOT / "tests/support/fixtures/gfx2/wm_wire.c", "sys/kern/gui.c",
                        "sys/kern/exec/appslot.c", "userland/lib/msg/fe_rules.c", rust, "-lgcc", "-o", work / "probe"], check=True)
        result = subprocess.run(["qemu-ppc" if ppc else "qemu-i386", work / "probe"], timeout=30)
        if result.returncode:
            raise Failure(f"WM wire failed rc={result.returncode}")


if __name__ == "__main__":
    main(lambda config: None, verify)
