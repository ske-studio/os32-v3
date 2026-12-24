"""Exercise hsync comparison, replacement and diagnostics against a mock file KAPI."""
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


def run_probe(*flags):
    gcc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "hsync-copy"
        subprocess.run([gcc, *flags, "-ffreestanding", "-nostdlib", "-static", "-fno-pie",
                        "-fno-stack-protector", "-std=gnu11", "-O2", "-ffunction-sections",
                        "-fdata-sections", "-Wl,--gc-sections", "-D__cdecl=", "-DNDEBUG", "-I.",
                        *include_flags(ROOT), "tests/support/fixtures/hsync_samesize/copy.c",
                        "sys/kern/kprintf.c", "sys/kern/kprintf_attr.c", "lib/bootjson.c", "lib/corejson/core_json.c", "sys/kern/kstring_c.c", "-o", exe], check=True)
        return subprocess.check_output(["qemu-i386", exe], text=True)


def verify(config):
    output = run_probe()
    copies, *comparisons = output.split("compare-case ")
    cases = copies.split("case ")[1:]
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

    # rc, copied, unchanged, metadata_updated, errors; then observed file state.
    checks = [
        ("dry-copy", "PLAN", "content_changed", "0 1 0 0 0 writes=0 sets=0 byte=A time=5"),
        ("copy verify", "UPDATE", "content_changed", "0 1 0 0 0 writes=1 sets=1 byte=B time=5"),
        ("same dry-same", "SAME", "content_same", "0 0 1 0 0 writes=0 sets=0 byte=B time=5"),
        ("dry-time", "PLAN", "mtime_only", "0 0 0 1 0 writes=0 sets=0 byte=B time=5"),
        ("time", "MTIME", "mtime_only", "0 0 0 1 0 writes=0 sets=1 byte=B time=6"),
        ("unknown dry-unknown", "SAME", "mtime_unknown", "0 0 1 0 0 writes=0 sets=0 byte=B time=6"),
        ("nosys", "SAME", "mtime_unsupported", "0 0 1 0 0 writes=0 sets=1 byte=B time=6"),
        ("read-error dry-error", "FAIL", "io_error", "1 0 0 0 1 writes=0 sets=0 byte=B time=6"),
        ("crc-copy", "UPDATE", "content_changed", "0 1 0 0 0 writes=1 sets=1 byte=B time=6"),
        ("crc-same", "SAME", "content_same", "0 0 1 0 0 writes=0 sets=0 byte=B time=6"),
        ("crc-time", "MTIME", "mtime_only", "0 0 0 1 0 writes=0 sets=1 byte=B time=7"),
        ("stale-crc stale-time stale-size", "FAIL", "source_changed", "1 0 0 0 1 writes=0 sets=0 byte=B time=7"),
        ("manifest-crc", "UPDATE", "content_changed", "0 1 0 0 0 writes=1 sets=1 byte=B time=8"),
    ]
    for names, action, reason, state in checks:
        for name in names.split():
            runs = [run for run in comparisons if run.startswith(name + "\n")]
            if len(runs) != (2 if name in ("read-error", "dry-error") else 1):
                raise Failure(f"missing comparison {name}")
            for run in runs:
                if (f"result {state}" not in run.splitlines() or f"  {action} /" not in run
                        or f"reason={reason}" not in run or run.count("  FAIL ") != (action == "FAIL")
                        or run.count("  PLAN ") != (action == "PLAN")):
                    raise Failure(f"wrong comparison {name}: {run}")
                if name in ("unknown", "dry-unknown", "nosys") and f"1 件 reason={reason}" not in run:
                    raise Failure(f"missing mtime skip count: {run}")
    manifest = comparisons[-1].splitlines()
    if (manifest[0] != "manifest-unlisted" or "inventory_entries=0 skipped_names=0" not in manifest
            or "manifest result=0 copied=1 build=B" not in manifest
            or not any("UPDATE /hd0/.deploy/manifest.txt reason=content_changed" in line
                       for line in manifest)):
        raise Failure(f"unlisted manifest update failed: {manifest}")


if __name__ == "__main__":
    main(lambda config: None, verify)
