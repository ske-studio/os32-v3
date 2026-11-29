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
    fixture = Path("tests/support/fixtures/sndl_frames/reference")
    snd = Path("userland/lib/snd")
    run("cargo", "rustc", "--release", "--locked", "--features", "guest",
        "--manifest-path", "lib/mucom88/Cargo.toml", "--target-dir", out, "--crate-type", "staticlib")
    players = []
    for name, chip, voice in (("reference", fixture, fixture / "fmvoice.c"),
                              ("candidate", Path("lib/os32_opna/src"), snd / "fmvoice.c")):
        # Separate host libraries keep each no_std crate's panic handler private.
        opna = out / f"{name}.so"
        run("rustc", "--edition=2021", "--crate-type=cdylib", "-Cpanic=abort", "-O",
            chip / "lib.rs", "-o", opna)
        binary = out / name
        flags = ["-DMUCOM_REFERENCE_UPLOAD"] if name == "reference" else []
        run("cc", *flags, "-O2", "-ffunction-sections", "-Wno-attributes", "-Wl,--gc-sections",
            "-Wl,--wrap=open", "-Wl,--export-dynamic-symbol=synth_panic", "-I.", "-Isdk/include",
            "-Isdk/include/os32", "-Iuserland/lib/snd", "-DMUCOM_PLAYER", "-DMUCOM_COMMAND",
            "tests/support/fixtures/mucom88/song_pcm.c", "userland/cmds/mucom/compile.c",
            voice, *(snd / (file + ".c") for file in ("chip", "mix", "render", "pump", "panic")),
            out / "release/libmucom88.a", opna, "-o", binary)
        players.append(binary)
    return players


def compare_songs(out):
    reference, candidate = song_players(out)
    for number in range(1, 4):
        song = Path(f"tests/support/fixtures/mucom88/reference/sampl{number}.mub")
        for rate in (44100, 22050):
            data = []
            for player, capacity, accepted in ((reference, 512, 512), (candidate, 257, 37)):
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


def verify(config):
    run("make", str(ARCHIVE.resolve()))
    with tempfile.TemporaryDirectory() as tmp:
        elf = Path(tmp)/"upload"
        cc = Path(os.environ["CROSS_DIR"])/"bin/i386-elf-gcc"
        run(cc, "-Os", "-ffunction-sections", "-fdata-sections", "-nostartfiles",
            "-Wl,--gc-sections,-e,_start", "-I.", "-Isdk/include", "-Isdk/include/os32",
            "-march=i386", "tests/support/fixtures/mucom88/pcm_upload.c", ARCHIVE, "-o", elf)
        result = subprocess.run(["qemu-i386", elf], capture_output=True)
        if result.returncode:
            raise Failure(result.stderr.decode())
        compare_songs(Path(tmp))


if __name__ == "__main__":
    main(lambda config: None, verify)
