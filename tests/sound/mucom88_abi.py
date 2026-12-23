"""Link the private C ABI and the release Rust archive for each OS32 CPU."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.messages import message_include
from tests.support.media import Failure, main, run


def verify(config):
    pc = config == "pc98"
    cpu, prefix = ("i686", "i386") if pc else ("powerpc", "powerpc")
    target = cpu + "-os32-none"
    cross = "CROSS_DIR" if pc else "PPC_CROSS_DIR"
    default = Path.home() / "opt" / ("cross" if pc else "cross-ppc")
    tool = str(Path(os.environ.get(cross, default)) / "bin" / (prefix + "-elf-"))
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        flags = "-Crelocation-model=static" + (" -Ctarget-cpu=i386" if pc else "")
        subprocess.run(["cargo", "rustc", "--release", "--locked", "--features", "guest,layout-test",
                        "--manifest-path", "lib/mucom88/Cargo.toml", "--target-dir", out,
                        "--target", "sdk/rust/" + target + ".json", "--crate-type", "staticlib",
                        "-Zjson-target-spec", "-Zbuild-std=core,compiler_builtins",
                        "-Zbuild-std-features=compiler-builtins-mem"],
                       env=dict(os.environ, RUSTFLAGS=flags), check=True)
        elf = out / "probe"
        cli = Path("userland/cmds/mucom")
        run(tool + "gcc", message_include(tmp), "-Itests/support/fixtures/i18n", "-Os", "-I.", "-nostdlib", "-static", "-ffreestanding",
            *(["-march=i386"] if pc else ["-mcpu=750", "-msdata=none"]),
            "-ffunction-sections", "-Wl,--gc-sections,-e,_start,-u,mucom_abort",
            "-Wl,-u,layout,-u,MUCOM_RUST_LAYOUT,-u,info_layout,-u,MUCOM_INFO_LAYOUT,-z,noexecstack",
            "tests/support/fixtures/mucom88/probe.c", cli / "compile.c", cli / "play.c",
            out / target / "release/libmucom88.a", "-lgcc", "-o", elf)
        if subprocess.check_output([tool + "nm", "-u", elf]).strip():
            raise Failure("unresolved runtime")
        symbols = {line.split()[-1] for line in subprocess.check_output(
            [tool + "nm", "--defined-only", elf], text=True).splitlines()}
        if not {"mucom_voice_filename", "mucom_compile_bank", "mucom_compile_info", "mucom_compile_mub"} <= symbols:
            raise Failure("missing voice ABI in final ELF")
        if not {"mucom_pcm_table", "mucom_set_pcm"} <= symbols:
            raise Failure("missing PCM ABI in final ELF")
        for name in ("c", "rust", "info_c", "info_rust"):
            run(tool + "objcopy", "--dump-section", f".mucom_{name}={out / name}", elf)
        if (out / "info_c").read_bytes() != (out / "info_rust").read_bytes():
            raise Failure("compile info layout mismatch")
        layout = (out / "c").read_bytes()
        if len(layout) != 13 or layout != (out / "rust").read_bytes():
            raise Failure("event layout mismatch")
        symbols = subprocess.check_output([tool + "nm", "--defined-only", elf], text=True)
        if not any(line.endswith(" T mucom_stop") for line in symbols.splitlines()):
            raise Failure("missing mucom_stop in final ELF")
        if pc:
            run(sys.executable, "tools/check_isa386.py", "--integer-only", elf)
        run("qemu-i386" if pc else "qemu-ppc", elf)


if __name__ == "__main__":
    main(lambda config: None, verify)
