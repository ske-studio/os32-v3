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
