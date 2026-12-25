"""One LAN stream per link session. See LAN_STREAM_DESIGN §2-4 H0–H9."""
import os
from struct import Struct

S_OPEN, S_OPENED, S_DATA, S_WANT = range(21, 25)
FILE_R, IMAGE_R, FILE_W = range(1, 4)
TRUNC = PUSH = RESTART = 1
ORG = 2
BLOCK = 1024
WINDOW = 16 * BLOCK
OPENED = Struct("<iQQ")
WORD = Struct("<I")
STALE = -11


class StreamLedger:
    def __init__(self, io, clock, send, image=None):
        self.io, self.clock, self.send = io, clock, send
        self.image = image
        self.cur = 0
        self.src = None

    def _close(self):
        if isinstance(self.src, int):
            os.close(self.src)
        self.src = None

    def retire(self):
        self._close()
        self.cur = 0

    def _finish(self, status):
        self._close()
        self.reply = OPENED.pack(status, 0, 0)

    def _opened(self):
        grant = self.start + WINDOW if self.src is not None and self.kind == FILE_W else 0
        self.send(S_OPENED, 0, self.cur, 0, grant, self.reply)

    def _open(self, rid, seq, ack, body):
        self.retire()
        self.cur = rid
        self.start = self.sent = self.wpos = seq
        self.grant = ack
        self.hole = False
        self.count = 0
        self.kind, flags = body[:2]
        self.unit = 512 if self.kind == IMAGE_R else 1
        self.org = 0
        path = body[2:]
        if flags & ORG:
            self.org = int.from_bytes(path[:8], "little")
            path = path[8:]
        result = self.io.open(path, self.kind, flags & ~ORG, self.org + seq, self.image)
        if isinstance(result, int):
            self._finish(result)
            return
        self.src, size, mtime = result
        self.end = max(0, size - self.org) // self.unit
        self.reply = OPENED.pack(0, size, mtime)

    def receive(self, op, flags, rid, seq, ack, body):
        if not rid or rid < self.cur or (rid > self.cur and op != S_OPEN):
            return
        self._expire()
        if op == S_OPEN:
            if rid > self.cur:
                self._open(rid, seq, ack, body)
            else:
                self.sent = self.start
            self._opened()
        elif self.src is None:
            self._opened()
        elif op == S_WANT and self.kind != FILE_W:
            self.grant = max(self.grant, WORD.unpack(body)[0])
            if flags & RESTART:
                self.sent = ack
        elif op == S_DATA and self.kind == FILE_W:
            self._write(flags, seq, body)
        self.last = self.clock()

    def _write(self, flags, seq, body):
        restart = seq > self.wpos
        if restart:
            if self.hole:
                return
            self.hole = True
        elif seq == self.wpos:
            status = self.io.write(self.src, self.org + self.wpos, body)
            if status < 0:
                self._finish(status)
                self._opened()
                return
            self.wpos += len(body)
            self.hole = False
            self.count += 1
            if self.count < 4 and not flags & PUSH:
                return
            self.count = 0
        self.send(S_WANT, RESTART if restart else 0, self.cur, 0, self.wpos,
                  WORD.pack(self.wpos + WINDOW))

    def busy(self):
        if self.src is None or self.kind == FILE_W:
            return False
        limit = min(self.end, self.sent + BLOCK // self.unit)
        return self.sent < limit and limit <= self.grant

    def _expire(self):
        if self.src is not None and self.clock() - self.last >= 5:
            self._finish(STALE)

    def poll(self, budget=8):
        self._expire()
        for _ in range(budget):
            if not self.busy():
                break
            length = min(BLOCK, (self.end - self.sent) * self.unit)
            data = self.io.read(self.src, self.org + self.sent * self.unit, length)
            if isinstance(data, int):
                self._finish(data)
                self._opened()
                break
            self.send(S_DATA, 0, self.cur, self.sent, 0, data)
            self.sent += len(data) // self.unit
            if len(data) < length:
                self.end = self.sent
            self.last = self.clock()
