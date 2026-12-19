"""期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19。"""
import os
from pathlib import Path
from struct import pack, unpack_from
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT)]
from tests.support.media import Failure, main
from host_bulk import BulkLedger, FS_META, FS_RESULT, OPEN, PROBE
from host_fs_meta import execute_meta
from serialfs_host import HostFS


def check(ok, message):
    if not ok:
        raise Failure(message)


def request(kind, *paths, count=0, cursor=0):
    return pack("<BBHII", 1, kind, 0, count, cursor) + b"".join(
        pack("<H", len(path)) + path for path in paths)


def verify_fs(root, fs):
    vectors = {}
    for line in (ROOT / "tests/support/fixtures/lan_bulk_vectors.txt").read_text().splitlines():
        if line.startswith(("FS_META ", "FS_RESULT ")):
            op, kind, opcode, *chunks = line.split()
            check(int(opcode, 16) == (FS_META if op == "FS_META" else FS_RESULT), "opcode")
            vectors[op, kind] = bytes.fromhex("".join(chunks))

    def run(body):
        return execute_meta(fs, 0x12345678, body)

    def vector(kind):
        result = run(vectors["FS_META", "BULK_" + kind])
        check(result == vectors["FS_RESULT", "BULK_" + kind], "vector " + kind)

    a, b = root / "a", root / "b"
    vector("MKDIR")
    vector("RMDIR")
    with a.open("wb") as stream:
        stream.truncate(0x12345678)
    os.utime(a, (0x76543210, 0x76543210))
    vector("STAT")
    os.link(a, b)
    vector("SAME_FILE")
    b.unlink()
    b.write_bytes(b"old")
    check(run(request(9, b"a", b"b"))[-1:] == b"\x00", "distinct files")
    vector("RENAME")
    check(not a.exists() and b.stat().st_size == 0x12345678, "rename replacement")
    b.rename(a)
    vector("UNLINK_TARGET")
    a.touch()
    vector("UNLINK")
    check(run(request(1, b"a")) == vectors["FS_RESULT", "0"], "not found")
    for kind in ("SYNC", "RESOURCE_CHECK", "RESOURCE_REFRESH"):
        vector(kind)

    a.mkdir()
    (a / "a").touch()
    with (a / "a").open("wb") as stream:
        stream.truncate(0x12345678)
    (a / "b").touch()
    # The vector illustrates a one-record non-final page at cookie 0x1234.
    # Use the same entry at index zero and compare the record and header fields.
    example = vectors["FS_META", "BULK_LIST"]
    check(example == request(2, b"a", count=2, cursor=0x1234), "list request vector")
    expect = vectors["FS_RESULT", "BULK_LIST"]
    page = run(request(2, b"a", count=1))
    check(page == expect[:4] + pack("<I", 1) + expect[8:], "list result vector")
    check(run(example) == bytes(12), "list end")
    names = [b"a", b"b"]
    for i in reversed(range(16)):
        name = f"{i:02}".encode() + b"z" * 190
        (a / os.fsdecode(name)).touch()
        names.append(name)
    (a / "hidden\\name").touch()
    seen = []
    cursor = 0
    for _ in range(len(names)):
        page = run(request(2, b"a", count=100, cursor=cursor))
        status, cursor, count, reserved = unpack_from("<iIHH", page)
        check(len(page) <= 1400, "page overflow")
        check(status == reserved == 0 and count > 0, "page header")
        at = 12
        for _ in range(count):
            size, = unpack_from("<H", page, at)
            record = page[at + 2:at + 2 + size]
            check(size == 6 + record[5], "list record length")
            seen.append(record[6:])
            at += 2 + size
        check(at == len(page), "trailing records")
        if not cursor:
            break
    check(seen == sorted(names), "list cursor")

    invalid = pack("<iIHH", -9, 0, 0, 0)
    for body in (request(1, b"../outside"), request(3, b"new")[:-1],
                 request(3, b"new") + b"x", request(7, count=1), request(99),
                 request(2, b"a")):  # LIST with count=0
        check(run(body) == invalid, "invalid request")
    check(not (root / "new").exists(), "partial decode modified filesystem")

    sent = []
    ledger = BulkLedger(1, 2, 3, None, None, lambda *msg: sent.append(msg),
                        None, meta=run)
    def rx(op, rid, body, ack=0):
        return ledger.receive(1, 2, 3, op, rid, ack, body)
    mkdir = request(3, b"new")
    rx(FS_META, 1, mkdir)
    rx(FS_META, 1, mkdir)
    check(sent[-2:] == [(FS_RESULT, 1, bytes(12))] * 2, "replayed mutation")
    check(rx(OPEN, 1, mkdir) == -9 and rx(FS_META, 1, request(7)) == -9, "rid collision")
    check(rx(PROBE, 0, b"", ack=2) == -9, "future ack")
    check(rx(PROBE, 0, b"", ack=1) == 0 and rx(FS_META, 1, mkdir) == -11, "closed rid")
    rx(FS_META, 2, request(4, b"new"))
    check(sent[-1] == (FS_RESULT, 2, bytes(12)), "next rid")


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        fs = HostFS(tmp, allow_write=["/"])
        try:
            verify_fs(Path(tmp), fs)
        finally:
            fs.close()


if __name__ == "__main__":
    main(lambda config: None, verify)
