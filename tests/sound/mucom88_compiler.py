"""Rebuild the host compiler and compare its DATA to original 1.7 captures."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run


def build_command(out):
    run("cargo", "rustc", "--locked", "--manifest-path", "lib/mucom88/Cargo.toml",
        "--target-dir", out, "--release", "--features", "guest", "--crate-type", "staticlib")
    flags = ["-Wno-attributes", "-Isdk/include", "-Isdk/include/os32"]
    run("cc", *flags, "-DMUCOM_COMMAND", "-Dmain=command_main", "-c",
        "userland/cmds/mucom/compile.c", "-o", out / "command.o")
    run("cc", *flags, "-Wl,--gc-sections", Path("tests/support/fixtures/mucom88/host_command.c"), out / "command.o",
        out / "release/libmucom88.a", "-o", out / "mucom")


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        run("cargo", "test", "--locked", "--manifest-path", "lib/mucom88/Cargo.toml",
            "--target-dir", tmp)
        out = Path(tmp)
        fixtures = Path("tests/support/fixtures/mucom88")
        build_command(out)
        songs = out / "songs"
        songs.mkdir()
        shutil.copyfile("lib/mucom88/voice.dat", songs / "voice.dat")
        shutil.copyfile(fixtures / "metadata.muc", songs / "song.muc")
        args = [out / "mucom", "compile", "songs/song.muc", "-o", "saved.mub"]
        subprocess.run(args, cwd=out, check=True)
        expected = (fixtures / "metadata.mub").read_bytes()
        if (out / "saved.mub").read_bytes() != expected:
            raise Failure("saved MUB8 differs")
        (songs / "song.muc").write_bytes(b"#pcm missing.bin\r\nA c\r\n")
        if subprocess.run(args, cwd=out).returncode == 0 or (out / "saved.mub").read_bytes() != expected:
            raise Failure("missing PCM changed saved output")
        pcm = bytes(range(256)) * 257
        (songs / "missing.bin").write_bytes(pcm)
        subprocess.run(args, cwd=out, check=True)
        mub = (out / "saved.mub").read_bytes()
        start = int.from_bytes(mub[20:24], "little")
        if int.from_bytes(mub[24:28], "little") != len(pcm) or mub[start:] != pcm:
            raise Failure("explicit PCM missing from saved output")


if __name__ == "__main__":
    main(lambda config: None, verify)
