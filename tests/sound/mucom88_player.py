"""Exercise the PC-98 player with a short-write sndl sink and reference ticks."""
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run


def verify(config):
    sys.path.insert(0, str(Path("tools").resolve()))
    from mkpkg import load_plan, plan_packages
    packages, _ = plan_packages(load_plan("build/packages.yaml"), ".")
    normal = next(dict(files) for name, _, files in packages if name == "normal")
    paths = ["/bin/mucom.bin", "/bin/mucomplay.bin"]
    paths += ["/sys/share/mucom88/"+n for n in ("voice.dat","sampl1.muc","sampl2.muc","sampl3.muc")]
    paths += ["/sys/licenses/mucom88/"+n for n in ("license.txt","readme.txt","README.OS32")]
    if set(paths) - normal.keys():
        raise Failure("PC-98 package contents")
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        run("cargo", "rustc", "--release", "--locked", "--features", "guest",
            "--manifest-path", "lib/mucom88/Cargo.toml", "--target-dir", out, "--crate-type", "staticlib")
        flags = ["cc", "-Wno-attributes", "-Isdk/include", "-Isdk/include/os32"]
        cli = Path("userland/cmds/mucom")
        fixtures = Path("tests/support/fixtures/mucom88")
        run(*flags, "-DMUCOM_PLAYER", "-DMUCOM_COMMAND", "-c", cli/"compile.c", "-o", out/"input.o")
        run(*flags, "-DMUCOM_PLAYER", "-Dmain=player_main", "-c", cli/"play.c", "-o", out/"play.o")
        player = out/"player"
        run(*flags, "-Wl,--gc-sections", fixtures/"player_host.c", out/"input.o", out/"play.o",
            out/"release/libmucom88.a", "-o", player)
        parent = out/"mucom"
        run(*flags, "-DMUCOM_COMMAND", "-Dmain=command_main",
            "-c", cli/"compile.c", "-o", out/"command.o")
        run(*flags, "-Wl,--gc-sections", fixtures/"host_command.c", out/"command.o",
            out/"release/libmucom88.a", "-o", parent)
        path = 'my "song".mub'
        for env, code, message in [({}, 7, ""), ({"LOAD_FAILED":"1"}, 1, "sound component unavailable"),
                                   ({"LOAD_FAILED":"1","NO_PLAYER":"1"}, 1, "player launch failed")]:
            child = subprocess.run([parent, "play", path], text=True, capture_output=True,
                                   env={**os.environ, **env})
            if (child.returncode != code or message not in child.stderr or
                child.stdout.strip() != r'/bin/mucomplay.bin "my \"song\".mub"'):
                raise Failure("child result or path")
        for song in [Path("lib/mucom88/sampl3.muc"), fixtures/"reference/sampl3.mub"]:
            lines = subprocess.check_output([player, song, "20"], text=True, timeout=15).splitlines()
            if lines[-1] != "abort" or "sampl3.muc / Copyright(C) by Yuzo Koshiro" not in lines:
                raise Failure("Esc or sample credit")
            expected = []
            for tick, bank, reg, val in struct.iter_unpack("<IBBB", (fixtures/"reference/sampl3.rows").read_bytes()):
                frame = tick * 1152 * (256-197) * 44100 // 7987200
                if frame >= 19*512:
                    break
                expected.append(f"row {frame} {bank} {reg} {val}")
            if [line for line in lines if line.startswith("row ")] != expected:
                raise Failure("sample register frames")
        # The timing reference writes B=180 on tick 1, then B=210 on tick 31.
        # Each write follows the restart on that tick. The new period is
        # latched by the next restart, one interval later.
        lines = subprocess.check_output([player, fixtures/"reference/timing.mub", "45"],
                                        text=True, timeout=15).splitlines()
        beats = [int(line.split()[1]) for line in lines if line.endswith(" 0 39 56")]
        clocks = 0
        for tick in range(1, 40):
            clocks += 1152 * (256 - (180 if 3 <= tick <= 32 else 210))
            if beats[tick-1] != clocks * 44100 // 7987200:
                raise Failure("Timer B reload order")
        lines = subprocess.check_output([player, fixtures/"reference/note.mub", "0"],
                                        text=True, timeout=15).splitlines()
        if lines[-1] != "drain":
            raise Failure("natural end")


if __name__ == "__main__":
    main(lambda config: None, verify)
