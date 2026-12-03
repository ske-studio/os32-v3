"""Exercise the diagnostic capture, foreground export and acceptance checks."""

import base64
import gzip
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags

TOOL = ROOT / "tools/sound/snd-gap/verify_snd_gap.py"
SPEC = importlib.util.spec_from_file_location("verify_snd_gap", TOOL)
verifier = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(verifier)


def require(condition, message):
    if not condition:
        raise Failure(message)


def verify_export(folder):
    exe = folder / "capture"
    subprocess.run([
        "gcc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-D__cdecl=", "-DSND_GAP_DIAG",
        *include_flags(ROOT), "tests/support/fixtures/snd_gap/capture.c",
        "sys/kern/kdebug/snd_gap.c", "sys/hal/sound/snd2_seg.c", "-o", exe,
    ], check=True)
    subprocess.run(["qemu-x86_64", exe, folder], check=True)
    pcm = bytes(range(256)) * 8
    for name in ("submitted.pcm", "dma.pcm"):
        require((folder / name).read_bytes() == pcm, f"exported {name} bytes")
    require((folder / "dma-tail.pcm").read_bytes() == bytes(1024), "exported DMA tail offset")
    meta = json.loads((folder / "capture.json").read_text())
    require((meta["stop"], meta["played"], meta["periods"], meta["data_periods"],
             meta["max_pi_copy_us"]) == ("drain", 512, 3, 2, 11), "exported DRAIN counters")
    # The native host stub uses the SDK's unsigned long for u32. Separately,
    # verify_acceptance exercises the guest's 32-bit little-endian wire layout.
    records = list(struct.iter_unpack("@11L", (folder / "periods.bin").read_bytes()))
    require(len(records) == 3, "exported period record count")
    require(records[0][7:] == (10, 0, 0, 0), "prime append record")
    require(records[1][7:] == (16, 128, 128, 7), "PI margin append record")
    require(records[2][7:] == (0, 0, 0, 0), "empty period append record")


def write_windows(directory, pcm):
    def window(index, stop, data):
        result = dict(ok=True, rate=22050, frames_total=stop,
                      frames=len(data) // 4, pcm=base64.b64encode(data).decode())
        (directory / f"{index:02}.json").write_text(json.dumps(result))

    directory.mkdir(exist_ok=True)
    window(0, 1, bytes(4))
    total = len(pcm) // 4
    for index, start in enumerate(range(0, total, 10000), 1):
        stop = min(total, start + 10000)
        window(index, 1 + stop, pcm[4 * max(0, start - 100):4 * stop])


def verify_acceptance(folder):
    expected = gzip.decompress(verifier.REFERENCE.read_bytes())
    expected += bytes(-len(expected) % 1024)
    frames = len(expected) // 4
    periods = frames // 256
    take = folder / "take-01"
    take.mkdir()
    meta = dict(device="soft_opna", rate=22050, period=256, lead=7, stop="drain",
                rc=0, underruns=0, epoch=0, lost=0, played=frames, written=frames,
                periods=periods, data_periods=periods, max_pi_copy_us=0)
    (take / "capture.json").write_text(json.dumps(meta))
    for name in ("submitted.pcm", "dma.pcm"):
        (take / name).write_bytes(expected)
    (take / "dma-tail.pcm").touch()
    rows = [(256, i * 256, 0, 0, 0, 0, 0, 10, 0, 0, 0) for i in range(periods)]
    rows[1] = (*rows[1][:7], 16, 128, 128, 7)
    (take / "periods.bin").write_bytes(b"".join(struct.pack("<11I", *row) for row in rows))
    require(verifier.verify_ring(take, expected) == ([], 1), "guest ring match and margin count")

    sound = take / "sound"
    write_windows(sound, expected)
    require(not verifier.verify_external(sound, expected), "external PCM exact fixture")
    (sound / "00.json").write_text(json.dumps(dict(ok=True, rate=8000)))
    require(not verifier.verify_external(sound, expected), "external PCM after boot rate")
    start, stop = 2000, 2256
    write_windows(sound, expected[:4 * start] + bytes(4 * (stop - start)) + expected[4 * stop:])
    errors = verifier.verify_external(sound, expected)
    require("unexpected silence [2000, 2256)" in errors,
            "external silence despite guest ring match")
    (sound / "02.json").unlink()
    try:
        verifier.verify_external(sound, expected)
    except ValueError as exc:
        require("gap or reset" in str(exc), "external capture continuity")
    else:
        raise Failure("external capture continuity")
    print("PASS guest margin count, external 256-frame silence and capture continuity")


def verify(_config):
    with tempfile.TemporaryDirectory() as temporary:
        folder = Path(temporary)
        verify_export(folder)
        verify_acceptance(folder)


if __name__ == "__main__":
    main(lambda config: None, verify)
