"""Run a freestanding i386 fixture against the shared sound sources."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main

FIX = Path("tests/support/fixtures/midi")
SND = Path("userland/lib/snd")
CC = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
FLAGS = ["-std=gnu11", "-Os", "-ffreestanding", "-nostdlib", "-ffunction-sections",
         "-Wl,--gc-sections", "-I.", "-Isdk/include/os32", "-Isdk/include", "-D__cdecl="]


def build(exe, fixture, *extra):
    subprocess.run([CC, *FLAGS, FIX / fixture, SND / "midi.c", SND / "midi_host.c",
                    *extra, "-o", exe], check=True)


def run(exe, label):
    rc = subprocess.run(["qemu-i386", exe], timeout=10).returncode
    if rc == 1:
        raise Failure(label)
    if rc:
        raise RuntimeError(f"fixture exited with {rc}")


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "host"
        build(exe, "host.c")
        run(exe, "MIDI host contract")


if __name__ == "__main__":
    main(lambda config: None, verify)
