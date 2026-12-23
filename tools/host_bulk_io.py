"""Synchronous stream I/O on the link owner's directory-fd HostFS."""
import os
import struct

import serialfs_host as sfs
from host_bulk import FILE_R, FILE_W, IMAGE_R, TRUNC


class BulkIO:
    def __init__(self, fs):
        self.fs = fs

    def open(self, path, kind, flags, pos, image):
        try:
            if kind == IMAGE_R:
                return image(path) if image else sfs.ERR_NOTFOUND
            if not self.fs or not self.fs.secure:
                return -10  # OS32_ERR_NOSYS
            wire = b"/" + path.lstrip(b"/")
            if kind == FILE_R:
                manifest = self.fs.manifest
                entry = manifest.stat(wire)
                if entry is not None:
                    if pos and manifest._route(wire)[1] == b"new":
                        return sfs.ERR_INVAL
                    _, length, _ = struct.unpack("<BII", entry[1])
                    _, data = manifest.read(wire, 0, length)
                    return data, len(data), 0
            elif kind != FILE_W:
                return sfs.ERR_INVAL
            comps = self.fs._comps(wire)
            try:
                typ, _ = self.fs._kind(self.fs._stat_raw(comps))
            except FileNotFoundError:
                if kind != FILE_W:
                    raise
            else:
                if typ == sfs.KIND_DIR:
                    return sfs.ERR_ISDIR
                if typ != sfs.KIND_FILE:
                    return sfs.ERR_IO
            if kind == FILE_R:
                fd = self.fs.open_read_fd(comps)
            else:
                self.fs._need_write(comps)
                mode = os.O_WRONLY | os.O_NOFOLLOW | os.O_CREAT
                if flags & TRUNC:
                    mode |= os.O_TRUNC
                parent = self.fs._open_dir(comps[:-1])
                try:
                    fd = os.open(comps[-1], mode, 0o644, dir_fd=parent)
                finally:
                    os.close(parent)
            try:
                st = os.fstat(fd)
                return fd, st.st_size, st.st_mtime_ns
            except OSError:
                os.close(fd)
                raise
        except sfs.ManifestError as exc:
            return exc.code
        except (sfs.SfsError, OSError) as exc:
            return sfs._err(exc)

    @staticmethod
    def read(src, offset, length):
        if isinstance(src, bytes):
            return src[offset:offset + length]
        try:
            return os.pread(src, length, offset)
        except OSError as exc:
            return sfs._err(exc)

    def write(self, fd, offset, data):
        try:
            return self.fs._pwrite_all(fd, data, offset)
        except (sfs.SfsError, OSError) as exc:
            return sfs._err(exc)
