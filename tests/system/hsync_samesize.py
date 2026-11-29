"""Force a copy through hsync's file KAPI and inspect its diagnostic and cleanup."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify(config):
    gcc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "hsync-copy"
        subprocess.run([gcc, "-ffreestanding", "-nostdlib", "-static", "-fno-pie",
                        "-fno-stack-protector", "-std=gnu11", "-O2", "-ffunction-sections",
                        "-fdata-sections", "-Wl,--gc-sections", "-D__cdecl=", "-I.",
                        *include_flags(ROOT), "tests/support/fixtures/hsync_samesize/copy.c",
                        "sys/kern/kprintf.c", "sys/kern/kprintf_attr.c", "-o", exe], check=True)
        output = subprocess.check_output(["qemu-i386", exe], text=True)

    cases = output.split("case ")[1:]
    if len(cases) != 4:
        raise Failure("missing copy cases")
    for i, (actual, manifest, size) in enumerate([
            (b"B", b"A", 1), (b"A", b"B", 1), (b"B", b"B", 2), (b"A", b"A", 1)]):
        lines = cases[i].splitlines()
        details = [line for line in lines if line.startswith("  manifest ")]
        expected = (f"  manifest path=bin/gshell.bin expected_crc={zlib.crc32(manifest):08x}"
                    f" expected_size={size} actual_crc={zlib.crc32(actual):08x} actual_bytes=1")
        reason = "source_changed" if i == 3 else "manifest_crc_mismatch"
        if details != ([] if i == 3 else [expected]):
            raise Failure(f"wrong manifest detail for case {i+1}: {lines}")
        fails = [line for line in lines if line.startswith("  FAIL ")]
        if len(fails) != 1 or f"  FAIL /bin/gshell.bin reason={reason} " not in fails[0]:
            raise Failure(f"wrong copy failure: {lines}")
        if lines[-1] != "errors=1 copied=0 old=Z temp=0 writes=1":
            raise Failure(f"wrong failed replacement state: {lines}")


if __name__ == "__main__":
    main(lambda config: None, verify)
