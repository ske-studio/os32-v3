"""Exercise IME reader functions with recording input and FEP providers."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    fixture = Path("tests/support/fixtures/input_policy")
    source = Path("sys/kern/ime/ime.c").read_text()
    readers = []
    for name in ("ime_getchar_wait", "ime_note_cui_reader", "ime_trygetchar",
                 "ime_getkey_wait", "ime_trygetkey", "ime_getchar", "ime_getkey",
                 "ime_getchar_kapi", "ime_getkey_kapi"):
        start = re.search(rf"^(?:static )?(?:int|void) {name}\([^;\n]*?\)\s*\{{", source, re.M)
        if not start:
            raise Failure(f"missing IME reader {name}")
        end = start.end()
        depth = 1
        while depth:
            depth += (source[end] == "{") - (source[end] == "}")
            end += 1
        readers.append(source[start.start():end])
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        (tmp / "readers.inc").write_text("\n".join(readers))
        exe = tmp / "probe"
        subprocess.run([Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc",
                        "-Os", "-ffreestanding", "-nostdlib", "-static", "-D__cdecl=",
                        "-I.", "-I" + folder, "-Isys/include", "-Isdk/include/os32",
                        fixture / "ime_input_ops.c", fixture / "entry.S",
                        "sys/hal/input/input_service.c", "-o", exe], check=True)
        result = subprocess.run(["qemu-i386", exe], timeout=10)
        if result.returncode:
            raise Failure(f"IME input mismatch (probe {result.returncode})")


if __name__ == "__main__":
    main(lambda config: None, verify)
