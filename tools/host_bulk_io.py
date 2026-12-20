"""File I/O for BulkLedger. The link owner supplies its Linux HostFS."""
from concurrent.futures import ThreadPoolExecutor
import os

import serialfs_host as sfs
from host_bulk import INVALID, IO


class BulkIO:
    def __init__(self, fs):
        if not fs.secure:
            raise ValueError("bulk I/O requires a directory-fd HostFS")
        self.fs = fs
        self.worker = ThreadPoolExecutor(max_workers=1)

    def submit(self, operation, *args):
        return self.worker.submit(self._run, operation, args)

    def shutdown(self):
        """Called after the ledger has drained, before the owner closes HostFS."""
        self.worker.shutdown()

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
