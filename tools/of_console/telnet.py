"""Incremental Telnet negotiation and NVT decoding."""
import select
import socket


class Telnet:
    ending = b"\r\n"

    def __init__(self, host, port):
        self.sock = socket.create_connection((host, port), timeout=5)
        self.sock.settimeout(.1)
        self.mode = "data"
        self.options = {}
        self.cr = False

    def ready(self, timeout):
        """Wait outside the session lock until a read would not block."""
        return bool(select.select([self.sock], [], [], timeout)[0])

    def read(self):
        # The socket keeps its send timeout, so check readiness instead of
        # relying on MSG_DONTWAIT (CPython waits on timed sockets first).
        if not select.select([self.sock], [], [], 0)[0]:
            return None
        try:
            return self.sock.recv(4096)
        except (BlockingIOError, TimeoutError):
            return None

    def decode(self, raw):
        data, replies = bytearray(), bytearray()
        for c in raw:
            if self.mode == "sb":
                if c == 255:
                    self.mode = "sb_iac"
                continue
            if self.mode == "sb_iac":
                self.mode = "data" if c == 240 else "sb"
                continue
            if self.mode == "iac":
                self.mode = "data"
                if c in (251, 252, 253, 254):
                    self.mode = c
                elif c == 250:
                    self.mode = "sb"
                if c != 255:
                    continue
            elif self.mode != "data":
                cmd, self.mode = self.mode, "data"
                key = (cmd in (251, 252), c)
                if self.options.get(key) != cmd and cmd in (251, 253):
                    response = (253 if c in (1, 3) else 254) if cmd == 251 else 252
                    replies.extend((255, response, c))
                self.options[key] = cmd
                continue
            elif c == 255:
                self.mode = "iac"
                continue
            if self.cr:
                self.cr = False
                if c == 10:
                    data.append(10)
                    continue
                data.append(13)
                if c == 0:
                    continue
            self.cr = c == 13
            if not self.cr:
                data.append(c)
        return bytes(data), bytes(replies)

    def write(self, data):
        return self.sock.send(data)

    def close(self):
        self.sock.close()
