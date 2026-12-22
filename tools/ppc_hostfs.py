"""PLN1 adapter for the existing LAN SerialFS session contract.

For link-SH, use HostAgent(file_root=..., allow_write=..., peer=...). Its
SfsLink backend retains SFS replay state across link sessions; this PLN1
adapter and its reset() must not be used for that transport. Serial SFS and
netcd continue to use their existing tools.
"""
import struct

import host_sfs_link
import serialfs_host as sfs


class HostFS:
    def __init__(self, root, allow_write, mac, peer):
        self.fs = sfs.HostFS(root, allow_write=allow_write)
        self.mac, self.peer = mac, peer
        self.reset()

    def reset(self):
        self.server = sfs.Server(self.fs, max_payload=sfs.LAN_MAX_PAYLOAD)
        self.adapter = host_sfs_link.LanServer(self.mac, self.server, peer=self.peer)

    def handle_complete_sfs(self, frame, source):
        parsed = sfs.try_frame(frame, 0, sfs.LAN_MAX_PAYLOAD)
        if parsed[0] != 'frame' or parsed[1] != len(frame):
            return None
        packet = self.mac + source + struct.pack('>H', host_sfs_link.ETHERTYPE) + frame
        reply = self.adapter.handle(packet)
        if reply is None:
            return None
        parsed = sfs.try_frame(reply, 14, sfs.LAN_MAX_PAYLOAD)
        return reply[14:14 + parsed[1]] if parsed[0] == 'frame' else None
