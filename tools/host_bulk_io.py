"""File I/O for BulkLedger. The link owner supplies its Linux HostFS."""
from concurrent.futures import Future, ThreadPoolExecutor
import os
import struct

import serialfs_host as sfs
from host_bulk import INVALID, IO


class BulkIO:
    def __init__(self, fs):
        if not fs.secure:
            raise ValueError("bulk I/O requires a directory-fd HostFS")
        self.fs = fs
        self.worker = ThreadPoolExecutor(max_workers=1)
        self.ready, self._wake = os.pipe()
        os.set_blocking(self._wake, False)

    def submit(self, operation, *args):
        if operation == "open" and args[1] == 0:
            path, _, _, offset, size = args
            wire = b"/" + path.lstrip(b"/")
            try:
                stat = self.fs.manifest.stat(wire)
                if stat is not None:
                    if offset and self.fs.manifest._route(wire)[1] == b"new":
                        return self._ready(INVALID)  # HostFS.read: new is read from 0 only
                    _, length, _ = struct.unpack("<BII", stat[1])
                    _, data = self.fs.manifest.read(wire, 0, length)
                    return self._ready((data, min(size, max(0, len(data) - offset))))
            except sfs.ManifestError as exc:
                return self._ready(exc.code)
            except (sfs.SfsError, OSError) as exc:
                return self._ready(sfs._err(exc))
        if operation == "pread" and isinstance(args[0], bytes):
            snapshot, offset, length = args
            data = snapshot[offset:offset + length]
            return self._ready(data if len(data) == length else IO)
        if operation == "close" and isinstance(args[0], bytes):
            return self._ready(0)
        future = self.worker.submit(self._run, operation, args)
        future.add_done_callback(self._notify)
        return future

    def _notify(self, future):
        try:
            os.write(self._wake, b"\0")
        except BlockingIOError:
            pass  # select already has a wakeup pending

    @staticmethod
    def _ready(result):
        future = Future()
        future.set_result(result)
        return future

    def shutdown(self):
        """Called after the ledger has drained, before the owner closes HostFS."""
        self.worker.shutdown()
        os.close(self.ready)
        os.close(self._wake)

    def _run(self, operation, args):
        try:
            if operation == "open":
                return self._open(*args)
            if operation == "pread":
                fd, offset, length = args
                data = os.pread(fd, length, offset)
                return data if len(data) == length else IO
            if operation == "pwrite":
                fd, offset, data = args
                return self.fs._pwrite_all(fd, data, offset)
            if operation == "close":
                os.close(*args)
                return 0
            return INVALID
        except (sfs.SfsError, OSError) as exc:
            return sfs._err(exc)

    def _open(self, path, direction, flags, offset, size):
        comps = self.fs._comps(b"/" + path.lstrip(b"/"))
        if direction == 0:
            fd = self.fs.open_read_fd(comps)
            try:
                available = max(0, os.fstat(fd).st_size - offset)
                return fd, min(size, available)
            except OSError:
                os.close(fd)
                raise

        self.fs._need_write(comps)
        mode = os.O_WRONLY | os.O_NOFOLLOW
        if flags & 1:
            mode |= os.O_CREAT
        if flags & 2:
            mode |= os.O_TRUNC
        parent = self.fs._open_dir(comps[:-1])
        try:
            fd = os.open(comps[-1], mode, 0o644, dir_fd=parent)
        finally:
            os.close(parent)
        return fd, size
