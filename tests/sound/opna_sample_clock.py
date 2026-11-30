"""Replay captured ver1.2 writes at externally chosen sample positions."""
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run

FIXTURE = Path("tests/support/fixtures/mucom88")
REFERENCE = Path("tests/support/fixtures/sndl_frames/reference")
PRODUCT = Path("lib/os32_opna/src")
ROW = struct.Struct("<IBBB")


def timestamps(song, inject_csm):
    # Freeze the same sample positions on both renderers. The nominal B
    # oscillator is independent of the library; reload occurs on LOAD edges.
    records = []
    tick = sample = due = mode = nb = 0
    for t, bank, reg, value in ROW.iter_unpack((FIXTURE/f"reference/sampl{song}.rows").read_bytes()):
        if t != tick:
            sample = (due * 44100 + 7987199) // 7987200
            due += 2304 * (256 - nb)
            tick = t
        if sample >= 441000:
            break
        records.append((sample, bank, reg, value))
        if bank == 0 and reg == 0x26:
            nb = value
        if bank == 0 and reg == 0x27:
            if value & 2 and not mode & 2:
                crystal = sample * 7987200 // 44100
                due = (crystal // 2304 + 256 - nb) * 2304
            mode = value
    if inject_csm:
        records.extend((p, 2, 0, 0) for p in (1111, 1111, 1112, 13139))
        records.sort(key=lambda row: row[0])
    return b"".join(ROW.pack(*row) for row in records)


def compare(out, guest):
    cross = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    deps = Path("build/out/opna/pic/target/i386-os32-snd/release/deps")
    libs = []
    for name, source in (("scalar", REFERENCE), ("span", PRODUCT)):
        if guest:
            lib = out / f"{name}.a"
            flags = ["-Zunstable-options", "--target", "sdk/rust/i386-os32-snd.json",
                     "-L", f"dependency={deps}", "-Crelocation-model=static"]
            for crate in ("core", "compiler_builtins"):
                flags += ["--extern", f"{crate}={next(deps.glob(f'lib{crate}-*.rlib'))}"]
        else:
            lib = out / f"{name}.so"
            flags = []
        run("rustc", "--edition=2021", "--crate-type=" + ("staticlib" if guest else "cdylib"),
            "-Cpanic=abort", "-O", *flags, source / "lib.rs", "-o", lib)
        libs.append(lib)
    cases = [(1, False)]
    if not guest:
        cases += [(song, True) for song in (1, 2, 3)]
    for song, inject_csm in cases:
        rows = out / "rows.bin"
        rows.write_bytes(timestamps(song, inject_csm))
        for stride in (1, 2):
            results = []
            for index, lib in enumerate(libs):
                binary = out / "render"
                flags = ["-DGUEST", "-Os", "-nostartfiles", "-march=i386",
                         "-Wl,--gc-sections,-e,_start,-z,noexecstack"] if guest else ["-O2","-rdynamic"]
                run(cross if guest else "cc", *flags, "-I.", "-ffunction-sections",
                    f'-DFRAME_ROWS="{rows}"', f"-DSTRIDE={stride}", *(["-DSCALAR"] if index == 0 else []),
                    FIXTURE / "clock_pcm.c", lib, "-o", binary)
                start = time.monotonic()
                data = subprocess.check_output((["qemu-i386"] if guest else []) + [binary])
                elapsed = time.monotonic() - start
                print(f"{'qemu-i386' if guest else 'host'} sampl{song} {44100//stride}Hz "
                      f"{lib.stem} {elapsed:.3f}s {len(data)} bytes csm={int(inject_csm)}", flush=True)
                results.append(data)
            if len(results[0]) != 441000 * 4 // stride or results[0] != results[1]:
                i = next((i for i,(a,b) in enumerate(zip(*results)) if a != b), 0)
                raise Failure(f"injected PCM differs: song {song}, stride {stride}, byte {i}")


def verify(config):
    run("make", "opna-staticlib")
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        for module in PRODUCT.glob("*.rs"):
            shutil.copy(module, root)
        with (root / "lib.rs").open("a") as file:
            file.write(Path("tests/support/fixtures/sndl_frames/sample_clock.rs").read_text())
        run("rustc", "--edition=2021", "--cfg", "test", "-O", root/"lib.rs", "-o", root/"clock")
        if subprocess.run([root/"clock"]).returncode:
            raise Failure("sample clock boundary")
        compare(Path(tmp), False)
        compare(Path(tmp), True)


if __name__ == "__main__":
    main(lambda config: None, verify)
