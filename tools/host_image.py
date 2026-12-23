"""Resolve the install alias. StreamLedger owns the returned descriptor."""
import os

import serialfs_host as sfs


def open_image(iso, alias):
    if alias != b"install" or not iso:
        return sfs.ERR_NOTFOUND
    fd = os.open(iso, os.O_RDONLY)
    try:
        st = os.fstat(fd)
        if st.st_size % 512 or st.st_size >= 1 << 41 or not 0 <= st.st_mtime_ns < 1 << 64:
            return sfs.ERR_IO
        result = fd, st.st_size, st.st_mtime_ns
        fd = None
        return result
    finally:
        if fd is not None:
            os.close(fd)
