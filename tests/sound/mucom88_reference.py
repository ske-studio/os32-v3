"""Check the captured single note and its on-disk MUB8 sections."""
import hashlib
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main

FIXTURE = Path("tests/support/fixtures/mucom88/reference")


def verify(config):
    for line in (FIXTURE / "SHA256SUMS").read_text().splitlines():
        expected, name = line.split()
        if hashlib.sha256((FIXTURE / name).read_bytes()).hexdigest() != expected:
            raise Failure(f"{name} differs from capture")

    # ver1.2 ORG B000h. Sizes include every adjacent byte addressable by
    # the corresponding playback table index.
    image = (FIXTURE / "bin_music.dat").read_bytes()
    for name, address, size in [
        ("fm_volume", 0xBECA, 128), ("drum_volume", 0xC0A7, 16),
        ("lfo_jumps", 0xB60C, 258), ("pcm_pitch", 0xC0B8, 32),
        ("second_jumps", 0xB4DE, 48), ("fm_pitch", 0xC0D8, 32), ("ssg_pitch", 0xBA96, 32),
    ]:
        start = address - 0xB000
        if (Path("lib/mucom88") / (name + ".dat")).read_bytes() != image[start:start + size]:
            raise Failure(f"{name} differs from bin_music")

    raw = (FIXTURE / "note.mub").read_bytes()
    data = (FIXTURE / "note.data").read_bytes()
    header = struct.Struct("<4s6I3H2B2H2I32s")
    magic, start, size, tag, length, pcm, ps, jump, line, flags, system, target, channels, voices, player, pad, table = header.unpack_from(raw)
    if (start, tag, tag + length) != (header.size, start + len(data), len(raw)):
        raise Failure("invalid section bounds")
    source = (FIXTURE / "note.muc").read_bytes()
    tags = raw[tag:]
    if b"#mmlhash " + hashlib.md5(source).hexdigest().encode() + b"\r\n" not in tags:
        raise Failure("source hash missing from tag section")
    expected = header.pack(b"MUB8", 80, len(data), 80 + len(data), len(tags),
                           0, 0, 0, 0, 1, 1, 2, 11, 0, 0, 0, bytes(32))
    if raw != expected + data + tags or not tags.endswith(b"\0"):
        raise Failure("MUB8 reconstruction differs")
    first = 5 + int.from_bytes(data[6:8], "little")
    if data[first:first + 3] != bytes([24, 0x50, 0]):
        raise Failure("invalid A note or terminator")


if __name__ == "__main__":
    main(lambda config: None, verify)
