"""Host FS_META v1 bodies. The link owner supplies its HostFS and generation."""
from struct import Struct, pack

import serialfs_host as sfs

HEADER = Struct("<BBHII")
RESULT = Struct("<iIHH")
LENGTH = Struct("<H")
STAT, LIST, MKDIR, RMDIR, UNLINK, RENAME, SYNC, UNLINK_TARGET, SAME_FILE, CHECK, REFRESH = range(1, 12)
OPERATIONS = {STAT: "stat", MKDIR: "mkdir", RMDIR: "rmdir", UNLINK: "unlink",
              RENAME: "rename", UNLINK_TARGET: "unlink_target", SAME_FILE: "same_file"}


def _paths(body, number):
    at = HEADER.size
    paths = []
    for _ in range(number):
        if at + LENGTH.size > len(body):
            raise sfs.SfsError(sfs.ERR_INVAL)
        size, = LENGTH.unpack_from(body, at)
        at += LENGTH.size
        if not size or at + size > len(body):
            raise sfs.SfsError(sfs.ERR_INVAL)
        path = body[at:at + size]
        paths.append(path if path.startswith(b"/") else b"/" + path)
        at += size
    if at != len(body):
        raise sfs.SfsError(sfs.ERR_INVAL)
    return paths


def _list(fs, path, count, cursor):
    entries = fs._entries(fs._comps(path))
    data = bytearray()
    emitted = 0
    while cursor < len(entries):
        name, kind, size = entries[cursor]
        if len(name) <= sfs.PATH_MAX and b"\\" not in name:
            record = pack("<BIB", kind, min(size, 0xffffffff), len(name)) + name
            if emitted == count or RESULT.size + len(data) + 2 + len(record) > 1400:
                break
            data.extend(LENGTH.pack(len(record)) + record)
            emitted += 1
        cursor += 1
    next_cursor = cursor if cursor < len(entries) else 0
    return RESULT.pack(0, next_cursor, emitted, 0) + data


def execute_meta(fs, generation, body):
    """Return one FS_RESULT payload for a request admitted by BulkLedger."""
    try:
        if not HEADER.size <= len(body) <= 1400:
            raise sfs.SfsError(sfs.ERR_INVAL)
        version, kind, reserved, count, cursor = HEADER.unpack_from(body)
        if (version != 1 or reserved or not STAT <= kind <= REFRESH or
                (kind != LIST and (count or cursor)) or (kind == LIST and not count)):
            raise sfs.SfsError(sfs.ERR_INVAL)
        number = 0 if kind in (SYNC, CHECK, REFRESH) else 2 if kind in (RENAME, SAME_FILE) else 1
        paths = _paths(body, number)
        if kind == LIST:
            return _list(fs, paths[0], count, cursor)
        if kind in (CHECK, REFRESH):
            record = pack("<I", generation)
        elif kind == SYNC:
            record = b""  # SerialFS completes writes before returning.
        else:
            status, record = getattr(fs, OPERATIONS[kind])(*paths)
            if status:
                return RESULT.pack(status, 0, 0, 0)
        if record:
            return RESULT.pack(0, 0, 1, 0) + LENGTH.pack(len(record)) + record
        return RESULT.pack(0, 0, 0, 0)
    except (sfs.SfsError, sfs.ManifestError, OSError) as exc:
        return RESULT.pack(sfs._err(exc), 0, 0, 0)
