"""Byte checks from PADMAP_P0_DESIGN §§2,3,5 and addendum §4."""
from itertools import permutations
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main

GEN = Path("tools/gen_padmap.py")
GUID = "03000000341200007856000002010000"
BASE = GUID + ",Example,"
EXAMPLE = BASE + ("a:b31,dpup:h0.1,dpright:h1.2,leftx:a2~,lefty:a1,rightx:a7,"
                  "righty:a0,lefttrigger:+a2,righttrigger:-a2,platform:Linux,")


def table(*records):
    return bytes.fromhex("50 4d 41 50 01 00 40 00") + struct.pack("<I", len(records)) + b"".join(records)


def compare(actual, expected, label):
    if actual != expected:
        raise Failure(f"{label}: got {actual.hex()} expected {expected.hex()}")


def probe(actual, expected, index, kind, label):
    offset = 12 + index
    got = actual[offset:offset+1]
    want = expected[offset:offset+1]
    if got != want:
        raise Failure(f"pad2 {kind} mismatch {label} record[{index}] expected {want.hex()} got {got.hex()}")


def real_cases(run):
    db = Path("assets/padmap/gamecontrollerdb.txt").read_text(encoding="utf-8")
    rows = [(i, s) for i, s in enumerate(db.splitlines(), 1) if s and not s.startswith("#")]
    fixture = Path("tests/support/fixtures/padmap/expected.txt").read_text(encoding="utf-8")
    records = {}
    singles = []
    for (i, row), line in zip(rows, fixture.splitlines()[1:], strict=True):
        vid, pid, ver, codes = line.split(maxsplit=3)
        key = tuple(int(v, 16) for v in (vid, pid, ver))
        record = struct.pack("<3H2x", *key) + bytes.fromhex(codes) + bytes(34)
        records[key] = record
        actual = run(row, candidates=True)
        label = f"real line {i}"
        for index in range(8, 30):
            if record[index] & 128:
                probe(actual, table(record), index, "invert", label)
        singles.append((actual, table(record), label))
    if len(records) != 10 or len(rows) != 10:
        raise Failure("expected ten distinct USB keys")
    expected = table(*(records[k] for k in sorted(records)))
    synthetic(run)
    for args in singles:
        compare(*args)
    compare(run(db, candidates=True), expected, "real batch")
    compare(run("\n".join(s for _, s in reversed(rows)), candidates=True), expected, "reverse")


def synthetic(run):
    actual = run(EXAMPLE)
    expected = table(bytes.fromhex("3412785602010000 41000052 00000000 00000000 3f000000 e26167606a72") + bytes(34))
    for index, kind in [(24, "invert"), (28, "half"), (11, "hat")]:
        probe(actual, expected, index, kind, "synthetic line 1")
    compare(actual, expected, "example")
    extra = BASE + "dpup:h1.8,a:b0,b:+a2~,x:-a2~,y:+a2,start:-a2,guide:b31,platform:Linux"
    compare(run(extra), table(bytes.fromhex("3412785602010000 58000000 72000000 00000000 20eaf26a")
                              + bytes(40)), "half buttons")

    def simple(version, button=0):
        return struct.pack("<3H14xB43x", 0x1234, 0x5678, version, 0x20 + button)

    linux, windows, mac = [BASE + f"a:b{i},platform:{p}," for i, p in
                           enumerate(("Linux", "Windows", "Mac OS X"))]
    for order in permutations((linux, windows, mac)):
        batch = "\n".join(order)
        compare(run(batch, candidates=True), table(simple(258)), "Linux priority")
        run(batch, reject=True)
    compare(run(mac + "\n" + windows, candidates=True), table(simple(258, 1)), "Windows priority")
    for candidates in (True, False):
        compare(run(linux + "\n" + linux, candidates), table(simple(258)), "same rank")
        run(linux + "\n" + linux.replace("b0", "b1"), candidates, reject=True)
    run(linux + "\n" + windows + "\n" + windows.replace("b1", "b0"), True, reject=True)
    compare(run(linux + "\n" + windows.replace("b1", "b0")), table(simple(258)), "same mapping")
    versions = [256, *range(63)]
    batch = "\n".join(linux.replace("02010000,", v.to_bytes(2, "little").hex() + "0000,")
                      for v in versions)
    compare(run("  # empty\n"), table(), "empty")
    compare(run(batch + "\n" + batch), table(*map(simple, sorted(versions))), "64 sorted keys")
    run(batch + "\n" + linux, reject=True)
    for field in ("a:b32", "leftx:a8", "a:h2.1", "a:h0.3", "a:b1,a:b2", "unknown:b1",
                  "leftx:+a2", "lefty:b0", "a:a2", "a:a2~", "a:b0,guide:b32", "guide:b1",
                  "a:", "+a:b0", "a:b0,platform:Linux", "a:b0,crc:1234", "a:b0,"):
        run(BASE + field + ",platform:Linux", reject=True)
    for guid in ("0500" + GUID[4:], GUID[:-1], "xinput", GUID.replace("3412", "0000"),
                 GUID[:4] + "1000" + GUID[8:]):
        run(linux.replace(GUID, guid), reject=True)
    run(BASE + "a:b1", reject=True)


def check(generator, only=False):
    with tempfile.TemporaryDirectory() as tmp:
        src, out = Path(tmp)/"input", Path(tmp)/"output"

        def run(text, candidates=False, reject=False):
            src.write_text(text, encoding="utf-8")
            out.write_bytes(b"old")
            cmd = [sys.executable, "-B", generator, src, out]
            if candidates:
                cmd.append("--candidates")
            result = subprocess.run(cmd, capture_output=True, text=True)
            if reject:
                if not result.returncode or out.read_bytes() != b"old" or "error:" not in result.stderr:
                    raise Failure(f"rejection failed: {text}")
            elif result.returncode:
                raise Failure(result.stderr)
            return out.read_bytes()

        if only:
            synthetic(run)
        else:
            real_cases(run)


def standalone():
    check(GEN, True)
    print("synthetic PASS")
    if "--mutate" in sys.argv:
        original = GEN.read_text()
        for kind, old, new in (("invert", "0x80 if invert else 0", "0"),
                               ("half", "0x68", "0x70"), ("hat", "16 * hat", "0")):
            with tempfile.TemporaryDirectory() as tmp:
                path = Path(tmp)/GEN.name
                if original.count(old) != 1:
                    raise Failure(f"ambiguous mutation {kind}")
                path.write_text(original.replace(old, new))
                try:
                    check(path, True)
                except Failure as exc:
                    if not str(exc).startswith(f"pad2 {kind} mismatch "):
                        raise
                    print(exc)
                else:
                    raise Failure(f"missed {kind}")


if __name__ == "__main__":
    if "--synthetic" in sys.argv:
        standalone()
    else:
        main(lambda config: None, lambda config: check(GEN))
