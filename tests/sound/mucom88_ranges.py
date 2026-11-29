"""Exercise the U44 playback bounds through the file-saving command."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.sound.mucom88_compiler import build_command
from tests.support.media import Failure, main


def verify(config):
    fixtures = Path("tests/support/fixtures/mucom88")
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        build_command(out)
        songs = out / "songs"
        songs.mkdir()
        shutil.copyfile("lib/mucom88/voice.dat", songs / "voice.dat")
        src = songs / "score.muc"
        saved = out / "saved.mub"
        args = [out / "mucom", "compile", "songs/score.muc", "-o", saved]

        def compile_song(source):
            src.write_bytes(source)
            return subprocess.run(args, cwd=out, capture_output=True, timeout=10)

        golden = (fixtures / "ranges.mub").read_bytes()
        result = compile_song((fixtures / "ranges.muc").read_bytes())
        if result.returncode or saved.read_bytes() != golden:
            raise Failure("inside boundary MUB8 differs")

        # Full MUB8 files emitted by the pinned upstream 1.7 compiler.
        for name, song in (
            ("zero_first", "A c%0&c%1"),
            ("zero_last", "A c%1&c%0"),
            ("zero_reverb", "A v15R36c%0&c%1"),
            ("zero_chain", "A c%0&c%0&c%1&d%2"),
            ("zero_repeat_end", "A [c%0&c%1]2&d%2"),
            ("zero_repeat_start", "A c%2&[d%1&d%0]2"),
        ):
            result = compile_song(song.encode() + b"\r\n")
            if result.returncode or saved.read_bytes() != (fixtures / f"{name}.mub").read_bytes():
                raise Failure(f"tie MUB8 differs {name}: {result.stderr!r}")

        valid = [
            "A @1c", "A v15R-19c", "A v15R30c", "A V-1v15R37c",
            "H v15R34[)c]2", "I v15R35[)c/)]1", "J v15R35L)cv15",
            "A v15R36RF0)c", "A R55c", "J r%0c", "D R127c", "A o1K127c", "D b", "K b",
            "A c%200&c%55", "A v15R36c%255&c%1", "A v15R36c%200&c%55", "A C4T1c%1", "A C255T255c%254", "D @15E0,255,0,255,0,255c",
            "A v15R36" + "[" * 16 + "v15c" + "]0" * 16,
            "A v15R35[)Lc/(]2", "A v15R36L[c/)]1",
            "A " + "".join(f"@{i}c" for i in range(1, 33)) + "@1d",
        ]
        for song in valid:
            result = compile_song(song.encode())
            if result.returncode:
                raise Failure(f"inside rejected {song!r}: {result.stderr!r}")
        saved.write_bytes(golden)

        ssg = "SSG voice must be 0..15"
        drum = "rhythm pan instrument must be 0..5"
        fm = "FM voice must resolve to 1..254"
        pitch = "transposed semitone must be 0..11"
        reverb = "FM reverb index must be 0..27"
        mt = "use M, MF, MW, MC, ML or MD"
        env = "use SSG @0..15 without an envelope definition"
        duration = "note length must encode in 1..127 tick segments (single note 1..254)"
        tempo = "T requires tempo 1..255 and clock 4..255"
        cases = [
            ("D @16c", 1, 3, "D", ssg), ("E @-1c", 1, 3, "E", ssg),
            ("F @65536c", 1, 3, "F", ssg),
            ("# *1{@16}\r\nE *1", 1, 6, "E", ssg),
            ("10'G あp54c", 1, 8, "G", drum), ("G p63c", 1, 3, "G", drum),
            ("A @255c", 1, 3, "A", fm), ("J @0c", 1, 3, "J", fm),
            ("B @-1c", 1, 3, "B", fm), ('H @"xyzzy"c', 1, 3, "H", fm),
            ("A " + "".join(f"@{i}c" for i in range(1, 33)) + "@33d",
             1, 122, "A", "song supports at most 32 FM voices"),
            ("A o1K128c", 1, 9, "A", pitch), ("D o1K128d", 1, 9, "D", pitch),
            ("K @1o1K128c", 1, 11, "K", pitch), ("B o1c-", 1, 5, "B", pitch),
            ("A o1{cc-}", 1, 7, "A", pitch), ("D o1{c-c}", 1, 6, "D", pitch),
            ("A v15q3R37c16r", 1, 8, "A", reverb), ("A v15R-20c", 1, 6, "A", reverb),
            ("H v15R35[)c]2", 1, 10, "H", reverb),
            ("J v15R35L)c", 1, 10, "J", reverb),
            ("C R56c", 1, 3, "C", reverb), ("B v15R34[)c]0", 1, 10, "B", reverb),
            ("# *1{)c}\nH v15R35[*1]2", 1, 6, "H", reverb),
            ("A v15R36RF0)cRF1", 1, 14, "A", reverb),
            ("A v15R36c\\=2,-1\\", 1, 16, "A", reverb),
            ("A MT1,1c", 1, 3, "A", mt), ("K M T-2d", 1, 3, "K", mt),
            ("D @0=1,2,3,4,5,6c", 1, 3, "D", env), ("E @10=1,2,3,4,5,6", 1, 3, "E", env),
            ("B \\", 1, 3, "B", duration), ("A c%0", 1, 3, "A", duration), ("A c%255", 1, 3, "A", duration), ("I l0c", 1, 5, "I", duration),
            ("A c%0&d%1", 1, 3, "A", duration), ("A c%1&d%0", 1, 7, "A", duration),
            ("A [c%0]2c%1", 1, 4, "A", duration), ("A c%0&c%0", 1, 7, "A", duration),
            ("H C3T1c", 1, 5, "H", tempo),
            ("A T0c", 1, 3, "A", tempo),
        ]
        for song, row, column, part, reason in cases:
            result = compile_song(song.encode("cp932"))
            expected = f"mucom: songs/score.muc:{row}:{column}: part {part}: {reason}\n".encode()
            if result.returncode != 1 or result.stderr != expected or saved.read_bytes() != golden:
                raise Failure(f"range diagnostic differs {song!r}: {result.returncode}, {result.stderr!r}")


if __name__ == "__main__":
    main(lambda config: None, verify)
