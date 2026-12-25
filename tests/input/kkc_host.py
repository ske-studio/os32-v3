"""Exercise the FEP host with its i386 Rust archive and the distribution dictionary."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.ime_convert_keys import write_feed
from tests.support.media import Failure, main, make

ARCHIVE = "build/out/kkc/target/i386-os32-opna-kernel/release/libos32_kkc.a"


def build(config):
    make(str(Path(ARCHIVE).resolve()))


def verify(config):
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        write_feed(root)
        subprocess.run([sys.executable, "-B", "tools/kkc_build.py", "-o",
                        root / "dic", root / "con"], check=True)
        data = root / "data.s"
        data.write_text(f'.data\n.global dic,con,endcon\ndic: .incbin "{root}/dic"\n'
                        f'con: .incbin "{root}/con"\nendcon:\n')
        exe = root / "probe"
        common = [Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc",
                  "-Os", "-ffunction-sections", "-Wl,--gc-sections", "-ffreestanding",
                  "-nostdlib", "-static", "-D__cdecl=", "-DKKC_HOST",
                  "-I.", "-I" + folder, "-Isys/include", "-Isdk/include/os32",
                  "-Isys/fs", "-Isys/kern", "-Isys/kern/mm", "-Isys/kern/ime",
                  "-Ilib", "-Ilib/sqlite3", "-Isys/arch/x86",
                  "tests/support/fixtures/input_policy/entry.S", "sys/kern/ime/ime_romkana.c",
                  "sys/kern/kstring.c", "sys/kern/kstring_c.c", "lib/utf8.c", data, "-o", exe]
        for source in ("host.c", "store.c"):
            subprocess.run(common + ["tests/support/fixtures/kkc/" + source, ARCHIVE], check=True)
            result = subprocess.run(["qemu-i386", exe], timeout=10)
            if result.returncode:
                raise Failure(f"KKC host mismatch at {source} line {result.returncode}")


if __name__ == "__main__":
    main(build, verify)
