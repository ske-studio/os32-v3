"""Verify ADPCM upload, then compare the published PCM with the frozen one-frame chip."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run

ARCHIVE = Path("build/out/opna/pic/target/i386-os32-snd/release/libos32_opna.a")


def song_players(out):
    snd = Path("userland/lib/snd")
    run("cargo", "rustc", "--release", "--locked", "--features", "guest",
        "--manifest-path", "lib/mucom88/Cargo.toml", "--target-dir", out, "--crate-type", "staticlib")
    opna = out / "opna.so"
    run("rustc", "--edition=2021", "--crate-type=cdylib", "-Cpanic=abort", "-O",
        "lib/os32_opna/src/lib.rs", "-o", opna)
    binary = out / "player"
    run("cc", "-O2", "-ffunction-sections", "-Wno-attributes", "-Wl,--gc-sections",
        "-Wl,--wrap=open", "-Wl,--export-dynamic-symbol=synth_panic", "-I.", "-Isdk/include",
        "-Isdk/include/os32", "-Iuserland/lib/snd", "-DMUCOM_PLAYER", "-DMUCOM_COMMAND",
        "tests/support/fixtures/mucom88/song_pcm.c", "userland/cmds/mucom/compile.c",
        *(snd / (file + ".c") for file in ("fmvoice", "chip", "mix", "render", "pump", "panic")),
        out / "release/libmucom88.a", opna, "-o", binary)
    return binary


def compare_songs(out):
    player = song_players(out)
    for number in range(1, 4):
        song = Path(f"tests/support/fixtures/mucom88/reference/sampl{number}.mub")
        for rate in (44100, 22050):
            data = []
            for capacity, accepted in ((512, 512), (257, 37)):
                pcm = out / (player.name + ".pcm")
                run(player, song, str(rate), str(capacity), str(accepted), pcm)
                data.append(pcm.read_bytes())
            expected, actual = data
            if len(expected) != rate * 40 or len(actual) != len(expected):
                raise Failure(f"song PCM length {number} at {rate} Hz")
            if actual != expected:
                byte = next(i for i, (a, b) in enumerate(zip(expected, actual)) if a != b)
                raise Failure(f"song PCM differs: sampl{number}, {rate} Hz, "
                              f"frame {byte // 4}, channel {(byte % 4) // 2}")

    song = out / "finite.muc"
    song.write_text("A @1 v12 o4 l4 cde\n")
    for rate in (44100, 22050):
        recordings = []
        for accepted in (256, 37):
            pcm = out / "drain.pcm"
            run(player, song, str(rate), "256", str(accepted), pcm, "finite")
            recordings.append(pcm.read_bytes())
        if not recordings[0] or recordings[0] != recordings[1]:
            raise Failure("natural DRAIN PCM differs")
        complete = recordings[0]
        tail = len(complete) % 1024
        for action in ("escape", "fault"):
            pcm = out / "tail.pcm"
            run(player, song, str(rate), "256", "37", pcm, action)
            if tail < 8 or pcm.read_bytes() != complete[:len(complete)-tail+4]:
                raise Failure("final suffix abort")


def verify(config):
    run("make", str(ARCHIVE.resolve()))
    with tempfile.TemporaryDirectory() as tmp:
        elf = Path(tmp)/"upload"
        cc = Path(os.environ["CROSS_DIR"])/"bin/i386-elf-gcc"
        # Link the SDK call separately so the fixture can also provide the
        # resident implementation at the actual shlib table address.
        stub = Path(tmp) / "stub.o"
        public = Path(tmp) / "public.o"
        run(cc, "-Os", "-ffunction-sections", "-Isdk/include", "-Isdk/include/os32",
            "-Dsndl_adpcm_write=public_adpcm_write", "-c", "sdk/sndl/stub.c", "-o", stub)
        run(cc, "-nostdlib", "-r", "-Wl,--gc-sections,-u,public_adpcm_write", stub, "-o", public)
        run(cc, "-Os", "-ffunction-sections", "-fdata-sections", "-nostartfiles",
            "-Wl,--section-start=.sndl_test=0x80080000",
            "-Wl,--gc-sections,-e,_start", "-I.", "-Isdk/include", "-Isdk/include/os32",
            "-march=i386", "tests/support/fixtures/mucom88/pcm_upload.c", public, ARCHIVE, "-o", elf)
        result = subprocess.run(["qemu-i386", elf], capture_output=True)
        if result.returncode:
            raise Failure(result.stderr.decode())
        compare_songs(Path(tmp))


if __name__ == "__main__":
    main(lambda config: None, verify)
