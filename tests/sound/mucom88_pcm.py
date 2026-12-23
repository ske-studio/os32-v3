"""Compare song PCM under full and partial device writes and exercise final DRAIN."""
from pathlib import Path
import gzip
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.messages import message_include
from tests.support.media import Failure, main, run

def song_players(out):
    from tools.ops.kernel_includes import include_flags
    includes = include_flags(Path.cwd())
    run("cargo", "rustc", "--release", "--locked", "--features", "guest",
        "--manifest-path", "lib/mucom88/Cargo.toml", "--target-dir", out, "--crate-type", "staticlib")
    opna = out / "opna.so"
    run("rustc", "--edition=2021", "--crate-type=cdylib", "-Cpanic=abort", "-O",
        "--cfg", 'feature="kernel"', "lib/os32_opna/src/lib.rs", "-o", opna)
    # Exercise the same owner cleanup routine as exec, stubbing unrelated resources.
    finish = Path("sys/kern/exec/exec_finish.inc").read_text()
    start = finish.index("static void exec_reclaim_resources(int id)\n{")  # skip the K0b prototype
    end = finish.index("\n}", start) + 2
    (out / "reclaim.inc").write_text(finish[start:end])
    binary = out / "player"
    run("cc", message_include(out), "-Itests/support/fixtures/i18n", "-O2", "-ffunction-sections", "-Wno-attributes", "-Wl,--gc-sections",
        "-Wl,--export-dynamic-symbol=rust_eh_personality", "-Wl,--export-dynamic-symbol=synth_panic", "-I.", "-Isdk/include",
        "-Isdk/include/os32", "-Iuserland/lib/snd", "-DMUCOM_PLAYER", "-DMUCOM_COMMAND",
        "-I" + str(out), "-Wl,--wrap=soft_opna_open", "-Wl,--wrap=soft_opna_release",
        "sys/hal/sound/snd2_chip.c", "sys/dev/sound/soft_opna/soft_opna_chip.c",
        "tests/support/fixtures/mucom88/song_pcm.c", "userland/cmds/mucom/compile.c",
        *includes, "-D__cdecl=", "sys/dev/sound/soft_opna/soft_opna.c",
        "sys/dev/sound/soft_opna/soft_opna_run.c",
        out / "release/libmucom88.a", opna, "-o", binary)
    return binary


def reference_pcm(name):
    path = Path("tests/support/fixtures/mucom88") / (name + ".pcm.gz")
    return gzip.decompress(path.read_bytes())


def compare_songs(out):
    rate = 22050
    player = song_players(out)
    for number in range(1, 4):
        song = Path(f"tests/support/fixtures/mucom88/reference/sampl{number}.mub")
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

        if number == 1 and actual != reference_pcm("sampl1"):
            raise Failure("song PCM differs from ADPCM rhythm reference")

    song = out / "finite.muc"
    song.write_text("A @1 v12 o4 l4 cde\n")
    recordings = []
    for accepted in (256, 37):
        pcm = out / "drain.pcm"
        run(player, song, str(rate), "256", str(accepted), pcm, "finite")
        recordings.append(pcm.read_bytes())
    if not recordings[0] or recordings[0] != recordings[1]:
        raise Failure("natural DRAIN PCM differs")
    complete = recordings[0]
    reference = reference_pcm("finite")
    if complete != reference + bytes(-len(reference) % 1024):
        raise Failure("finite song PCM differs from old player")
    pcm = out / "restart.pcm"
    run(player, song, str(rate), "256", "37", pcm, "restart")
    if pcm.read_bytes() != complete:
        raise Failure("PCM after owner reclaim differs")
    if len(complete) % 1024:
        raise Failure("unaligned device DRAIN")
    pcm = out / "fault.pcm"
    run(player, song, str(rate), "256", "37", pcm, "fault")
    if pcm.read_bytes() != complete[:len(complete)-1024+37*4]:
        raise Failure("final suffix abort")


def verify(config):
    run("make", "build/out/rhythm.pak")
    with tempfile.TemporaryDirectory() as tmp:
        compare_songs(Path(tmp))


if __name__ == "__main__":
    main(lambda config: None, verify)
