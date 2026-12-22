"""SFS CALL backend for P4b (LAN_OPERATOR_DESIGN §5).

Create one SfsLink(root, allow_write=(), peer=None) per host generation and
retain it across ALL link handles/rids. call(frame, source) takes exactly the
<len> WDATA bytes and the six-byte peer MAC, and returns the DATA body (bytes).
An empty body means no SFS response, including BYE and ignored/stale replays;
P4b must still send 200. ValueError means malformed framing or wrong peer;
P4b must report a failed call, not retry a filesystem operation. The caller
validates the SFS CALL declaration/WDATA length and owns the host wall-clock deadline.
Construct a new instance on host generation change; never reset per rid.

HostFS, Server and LanServer are the raw LAN backend, with their existing
path policy, session and replay rules. The Ethernet envelope here is only an
in-memory bridge to that backend: no socket, new cache or filesystem logic.
SFS codecs are explicitly little endian; no diagnostic BE payload is decoded.
"""
import struct

from host_image import ImageStore
import serialfs_host as sfs

ETHERTYPE = 0x88B5
ETH_HDR = 14
ETH_MIN = 60
BROADCAST = b"\xff" * 6
MARK = b"\x05SF"
BLOCK_OPS = (0x30, 0x31, 0x32)


class LanServer:
    """Ethernet envelope and one-session duplicate tracking around Server."""

    def __init__(self, mac, server, peer=None, image=None):
        self.mac = mac
        self.server = server
        self.peer = peer
        self.image = image
        self.nonce = None
        self.hello_response = None
        self.high_seq = 0
        self.last_request = None
        self.last_response = None

    def handle(self, packet):
        if (len(packet) < ETH_HDR + len(MARK) or
                packet[12:14] != struct.pack(">H", ETHERTYPE) or
                packet[14:17] != MARK or packet[6:12] == self.mac):
            return None
        parsed = sfs.try_frame(packet, ETH_HDR, sfs.LAN_MAX_PAYLOAD)
        if parsed[0] != "frame":
            return None
        fr = parsed[2]
        src, dst = packet[6:12], packet[:6]
        # Keep the first HELLO sender even after BYE, across session changes.
        # An explicit --peer pins this choice before the first HELLO.
        if self.peer is not None and src != self.peer:
            return None
        request = packet[ETH_HDR:ETH_HDR + parsed[1]]
        if fr.type == sfs.T_HELLO:
            if (dst not in (self.mac, BROADCAST) or fr.sid != 0 or
                    fr.seq != 0 or len(fr.payload) < 8):
                return None
            nonce = struct.unpack_from("<I", fr.payload, 4)[0]
            if self.server.sid and src == self.peer and nonce == self.nonce:
                response = self.hello_response
            else:
                old_sid = self.server.sid
                response = self.server.handle(fr)
                if self.image is not None and old_sid != self.server.sid:
                    if old_sid:
                        self.image.close_session(old_sid)
                    if self.server.sid:
                        self.image.open_session(self.server.sid)
                if response is None:
                    return None
                self.peer, self.nonce = src, nonce
                self.hello_response = response
                self.high_seq = 0
                self.last_request = self.last_response = None
        else:
            if dst != self.mac or (self.peer is not None and src != self.peer):
                return None
            if fr.type in (sfs.T_LOG, sfs.T_EXIT, sfs.T_DUMP) or fr.type & sfs.T_RESP:
                return None
            if fr.sid != self.server.sid or not fr.sid:
                response = self.server.handle(fr)
            elif fr.type == sfs.T_BYE:
                self.server.handle(fr)
                if self.image is not None:
                    self.image.close_session(fr.sid)
                self.nonce = self.hello_response = None
                return None
            elif not 1 <= fr.seq <= 0xfffe:
                # LE16 sequence numbers never wrap within a session.
                return None
            elif fr.seq <= self.high_seq:
                if fr.seq != self.high_seq or request != self.last_request:
                    return None
                response = self.last_response
            else:
                if self.image is not None and fr.type in BLOCK_OPS:
                    payload = self.image.dispatch(fr.sid, fr.type, fr.payload)
                    response = sfs.encode(fr.type | sfs.T_RESP, fr.sid, fr.seq, payload,
                                          self.server.max_payload)
                else:
                    response = self.server.handle(fr)
                self.high_seq = fr.seq
                self.last_request, self.last_response = request, response
        if response is None:
            return None
        out = src + self.mac + struct.pack(">H", ETHERTYPE) + response
        return out.ljust(ETH_MIN, b"\0")


MAX_FRAME = sfs.HDR_LEN + sfs.LAN_MAX_PAYLOAD + sfs.CRC_LEN
_LOCAL_MAC = b'\x02\x00\x00\x00\x00\x00'


class SfsLink:
    def __init__(self, root, allow_write=(), peer=None, iso=None):
        self.fs = sfs.HostFS(root, allow_write=allow_write)
        self.server = sfs.Server(self.fs, max_payload=sfs.LAN_MAX_PAYLOAD)
        images = {"install": iso} if iso else {}
        self.adapter = LanServer(_LOCAL_MAC, self.server, peer=peer, image=ImageStore(images))
        self.raw = LanServer(None, sfs.Server(self.fs, max_payload=sfs.LAN_MAX_PAYLOAD),
                             peer=peer, image=ImageStore(images))

    def call(self, frame, source):
        if len(source) != 6:
            raise ValueError('expected six-byte peer MAC')
        if self.adapter.peer is not None and source != self.adapter.peer:
            raise ValueError('unexpected SFS peer')
        if not 16 <= len(frame) <= MAX_FRAME or frame[:3] != MARK:
            raise ValueError('invalid SFS frame length or mark')
        parsed = sfs.try_frame(frame, 0, sfs.LAN_MAX_PAYLOAD)
        if parsed[0] != 'frame' or parsed[1] != len(frame):
            raise ValueError('invalid SFS frame length or CRC')
        # Choose a distinct local address even when the peer uses our default.
        local = bytes([source[0] ^ 2]) + source[1:]
        self.adapter.mac = local
        packet = local + source + struct.pack('>H', ETHERTYPE) + frame
        response = self.adapter.handle(packet)
        if response is None:
            return b''
        parsed = sfs.try_frame(response, ETH_HDR, sfs.LAN_MAX_PAYLOAD)
        return response[ETH_HDR:ETH_HDR + parsed[1]]
