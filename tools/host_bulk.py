"""LAN_BULK host ledger. One instance per established link generation.

io.submit(operation, *args) returns a future, polled on the event loop.
open(path, direction, flags, offset, size) returns (handle, actual_size).
pread(handle, offset, length) returns bytes, pwrite(handle, offset, bytes)
returns a count, close(handle) returns zero. Errors are negative OS32 values.
send(op, rid, body) reports admission. The link owns framing and epoch renewal.
"""
from dataclasses import dataclass, field
from struct import Struct

OPEN, OPENED, DATA, ACK, CLOSE, CLOSED, PROBE = range(12, 19)
FS_META, FS_RESULT = 19, 20
RESULT_BODY = Struct("<iIHH")
OPEN_BODY = Struct("<4BIIHH")
OPENED_BODY = Struct("<iIIBBHHH")
DATA_BODY = Struct("<IIHBB1024s")
ACK_BODY = Struct("<IIIIiI")
WORD = Struct("<I")
CLOSED_BODY = Struct("<iI")
IO, INVALID, STALE, BUSY, TIMEOUT = -1, -9, -11, -17, -19
BLOCK = 1024
MAX_ID = 0xffffffff
RTO = 200_000


def opened(status, ident=0, size=0, n=0, mode=0, slots=0, data=b""):
    return OPENED_BODY.pack(status, ident, size, n, mode, slots, len(data), 0) + data


@dataclass
class Done:
    rid: int
    request: bytes
    ident: int
    reply: bytes
    closed: bytes
    state = "DONE"


@dataclass
class Entry:
    rid: int
    request: bytes
    ident: int
    state: str = "OPEN_WAIT"
    reply: bytes = None
    closed: bytes = None
    direction: int = 0
    n: int = 0
    slots: int = 0
    offset: int = 0
    inline: bytes = None
    handle: object = None
    size: int = 0
    total: int = 0
    base: int = 0
    grant: int = 0
    next_frame: int = 0
    count: int = 0
    status: int = 0
    failed_offset: int = 0
    frames: dict = field(default_factory=dict)
    received: set = field(default_factory=set)
    written: set = field(default_factory=set)
    sent_at: dict = field(default_factory=dict)
    retries: dict = field(default_factory=dict)
    last_write: int = 0
    last_probe: int = 0
    ack_due: int = None
    ack_base: int = 0
    blocked: int = None
    future: object = None
    job: object = None
    closing: bool = False

    def length(self, f):
        return min(BLOCK, self.size - f * BLOCK)

    def burst_size(self, burst):
        return min(self.n, self.total - burst * self.n)


class BulkLedger:
    def __init__(self, sess, epoch, peer, io, clock_us, send, renew, slots=32, meta=None):
        if not 1 <= slots <= 32:
            raise ValueError("slots")
        self.session = (sess, epoch, peer)
        self.io, self.clock, self.send, self.renew = io, clock_us, send, renew
        self.meta = meta
        self.slots = slots
        self.entries = {}
        self.high = self.watermark = 0
        self.next_id = 1
        self.active = None
        self.retired = False

    def _submit(self, e, op, *args, done):
        e.job = done
        e.future = self.io.submit(op, *args)

    def retire(self):
        """Stop this generation. Keep polling until all owned I/O has drained."""
        self.retired = True
        if self.active:
            self.active.closing = True

    def receive(self, sess, epoch, peer, op, rid, ack, body):
        if self.retired or (sess, epoch, peer) != self.session:
            return STALE
        if op == PROBE and len(body) != (4 if rid else 0):
            return INVALID
        if ack > self.high or any(e.state != "DONE" for r, e in self.entries.items()
                                  if r <= ack):
            return INVALID
        if ack > self.watermark:
            self.entries = {r: e for r, e in self.entries.items() if r > ack}
            self.watermark = ack
        if op == FS_META and self.meta is not None:
            return self._meta(rid, bytes(body))
        if op == OPEN:
            return self._open(rid, bytes(body))
        if op == PROBE and rid == 0:
            return 0
        e = self.active
        if not e or rid != e.ident:
            for old in self.entries.values():
                if old.ident == rid and op in (ACK, DATA) and old.closed is not None:
                    return 0
                if op == CLOSE and old.ident == rid and old.closed is not None and body in (
                        WORD.pack(0), WORD.pack(1)):
                    self.send(CLOSED, rid, old.closed)
                    return 0
            return STALE
        if e.closing and op in (ACK, DATA):
            return 0
        if e.state == "OPEN_WAIT":
            return INVALID
        if op == CLOSE and body in (WORD.pack(1), WORD.pack(0)):
            if body == WORD.pack(0) and e.base != e.total:
                return INVALID
            e.closing = True
            self.poll()
        elif op == PROBE and e.direction:
            self._ack(e)
        elif op == DATA and e.direction and len(body) == DATA_BODY.size:
            return self._data(e, body)
        elif op == ACK and not e.direction and len(body) == ACK_BODY.size:
            return self._merge(e, *ACK_BODY.unpack(body))
        else:
            return INVALID
        return 0

    def _meta(self, rid, body):
        entry = self.entries.get(rid)
        if entry is not None:
            if entry.ident is None and entry.request == body:
                self.send(FS_RESULT, rid, entry.reply)
                return 0
            status = INVALID
        elif rid <= self.watermark:
            status = STALE
        elif rid != self.high + 1 or self.active:
            status = BUSY
        else:
            reply = self.meta(body)
            # META has a request id but no transfer id or CLOSE exchange.
            self.entries[rid] = Done(rid, body, None, reply, None)
            self.high = rid
            self.send(FS_RESULT, rid, reply)
            return 0
        self.send(FS_RESULT, rid, RESULT_BODY.pack(status, 0, 0, 0))
        return status

    def _open(self, rid, body):
        if rid in self.entries:
            e = self.entries[rid]
            if e.ident is None or e.request != body:
                self.send(OPENED, rid, opened(INVALID))
                return INVALID
            if e.state == "OPEN_WAIT" and e.reply is not None:
                self.poll()
            elif e.reply is not None:
                self.send(OPENED, rid, e.reply)
            return 0
        if rid <= self.watermark or rid != self.high + 1 or self.active:
            status = STALE if rid <= self.watermark else BUSY
            self.send(OPENED, rid, opened(status))
            return status
        if self.next_id > MAX_ID:
            self.retire()
            self.renew()
            return STALE
        e = Entry(rid, body, self.next_id)
        self.next_id += 1
        self.entries[rid] = self.active = e
        self.high = rid
        if len(body) >= OPEN_BODY.size:
            ver, direction, flags, n, off, size, length, slots = OPEN_BODY.unpack_from(body)
            path = body[OPEN_BODY.size:]
            if (ver == 1 and direction in (0, 1) and flags <= 3 and
                    1 <= n <= 32 and 1 <= slots <= 32 and len(path) == length and
                    0 < length <= 255 and b'\0' not in path and size <= MAX_ID - off):
                e.direction, e.n, e.offset = direction, n, off
                e.slots = min(slots, self.slots)
                e.size = size
                self._submit(e, "open", path, direction, flags, off, size,
                             done=self._opened)
                self.poll()
                return 0
        self._end_open(e, INVALID)
        return INVALID

    def _done(self, e):
        self.entries[e.rid] = Done(e.rid, e.request, e.ident, e.reply, e.closed)
        self.active = None

    def _end_open(self, e, status, data=b""):
        if e.inline is None:
            e.reply = opened(status)
        else:
            e.reply = opened(status, e.ident, 0 if status else e.size, e.n, 1,
                             e.slots, b"" if status else data)
            e.inline = None
        self._done(e)
        if not self.retired:
            self.send(OPENED, e.rid, e.reply)

    def _opened(self, e, result):
        if isinstance(result, int):
            self._end_open(e, result)
            return
        e.handle, actual = result
        if not 0 <= actual <= e.size or (e.direction and actual != e.size):
            e.status = IO
            e.closing = True
            return
        e.size = actual
        e.total = (actual + BLOCK - 1) // BLOCK
        e.grant = min(e.total, e.slots)
        if e.closing:
            return
        if not e.direction and actual <= BLOCK:
            self._submit(e, "pread", e.handle, e.offset, actual, done=self._inline)
            return
        e.reply = opened(0, e.ident, actual, e.n, 0, e.slots)

    def _inline(self, e, result):
        if isinstance(result, bytes) and len(result) == e.size:
            e.inline = result
        else:
            e.inline = b""
            e.status = result if isinstance(result, int) else IO
        e.closing = True

    def _closed(self, e, result):
        e.handle = None
        status = e.status or result
        if e.reply is None:
            self._end_open(e, status, e.inline)
        else:
            e.closed = CLOSED_BODY.pack(status, e.count)
            self._done(e)
            if not self.retired:
                self.send(CLOSED, e.ident, e.closed)

    def _ack(self, e):
        bits = sum(1 << (f - e.base) for f in e.frames) if e.direction else 0
        if self.retired:
            return
        if self.send(ACK, e.ident, ACK_BODY.pack(e.base, bits, 0, e.grant,
                                                 e.status, e.failed_offset)):
            e.ack_due = None
            e.ack_base = e.base
        elif e.ack_due is None:
            e.ack_due = self.clock()

    def _data(self, e, body):
        burst, off, length, k, n, data = DATA_BODY.unpack(body)
        f = burst * e.n + k
        if (k >= n or n != e.burst_size(burst) or f >= e.grant or
                length != e.length(f) or off != e.offset + f * BLOCK):
            return INVALID
        if e.state == "ACTIVE" and not e.closing and f >= e.base and f not in e.frames:
            e.frames[f] = data[:length]
            if f != e.base or f + 1 == e.grant:
                self._ack(e)
            elif e.ack_due is None:
                e.ack_due = self.clock() + 1000
        else:
            self._ack(e)
        self.poll()
        return 0

    def _wrote(self, e, count):
        off = e.offset + e.count
        remaining = e.length(e.base) - e.count % BLOCK
        if not 0 < count <= remaining:
            self._fail(e, count if count < 0 else IO, off)
            return
        e.count += count
        if count == remaining:
            del e.frames[e.base]
            e.base += 1
            e.grant = min(e.total, e.base + e.slots)
            if e.base == e.total:
                e.state = "CLOSE_WAIT"
            if e.base - e.ack_base >= 2 or e.base == e.total:
                self._ack(e)
            elif e.ack_due is None:
                e.ack_due = self.clock() + 1000

    def _fail(self, e, status, offset):
        e.status, e.failed_offset, e.state = status, offset, "FAILED"
        self._ack(e)

    def _merge(self, e, base, received, written, grant, status, failed):
        if (base > grant or grant > min(e.total, base + e.slots) or base > e.next_frame
                or written & ~received or (received and base + received.bit_length() > e.next_frame) or status > 0):
            return INVALID
        if e.status:
            self._ack(e)
            return 0
        before = len(e.written)
        previous_received = len(e.received)
        e.written.update(range(e.base, base))
        for bit in range(32):
            f = base + bit
            if f >= e.base and received & (1 << bit):
                e.received.add(f)
                if written & (1 << bit):
                    e.written.add(f)
        for f in e.written:
            e.frames.pop(f, None)
            e.sent_at.pop(f, None)
            e.retries.pop(f, None)
        if len(e.received) > previous_received or len(e.written) > before or grant > e.grant:
            e.retries.clear()
        if len(e.written) > before:
            e.last_write = self.clock()
        while e.base in e.written:
            e.written.remove(e.base)
            e.received.discard(e.base)
            e.base += 1
        e.count = min(e.size, e.base * BLOCK) + sum(e.length(f) for f in e.written)
        e.grant = max(e.grant, grant)
        if status:
            self._fail(e, status, failed)
        elif e.base == e.total:
            e.state = "CLOSE_WAIT"
        return 0

    def _read(self, e, result):
        f = e.next_frame
        if not isinstance(result, bytes) or len(result) != e.length(f):
            self._fail(e, result if isinstance(result, int) else IO, e.offset + f * BLOCK)
            return
        burst, k = divmod(f, e.n)
        e.frames[f] = DATA_BODY.pack(burst, e.offset + f * BLOCK, len(result), k,
                                     e.burst_size(burst), result)

    def _tx(self, e):
        now = self.clock()
        missing = [f for f in e.sent_at if f not in e.received]
        due = [f for f in missing if now - e.sent_at[f] >= RTO]
        if e.received - e.written or (not missing and e.next_frame == e.grant):
            if now - e.last_write >= 5_000_000:
                self._fail(e, TIMEOUT, e.offset + e.base * BLOCK)
                return
            if now - e.last_probe >= RTO:
                if self._admit(e, PROBE, WORD.pack(e.base)):
                    e.last_probe = now
                return
        if due:
            f = due[0]
            if e.retries.get(f, 0) >= 5:
                self._fail(e, TIMEOUT, e.offset + f * BLOCK)
                return
        elif e.next_frame < e.grant:
            f = e.next_frame
            if f not in e.frames:
                self._submit(e, "pread", e.handle, e.offset + f * BLOCK, e.length(f),
                             done=self._read)
                return
        else:
            return
        if self._admit(e, DATA, e.frames[f]):
            if f == e.next_frame:
                e.next_frame += 1
            else:
                e.retries[f] = e.retries.get(f, 0) + 1
            e.sent_at[f] = now

    def _admit(self, e, op, body):
        if e.blocked is not None and self.clock() - e.blocked >= 1_000_000:
            self._fail(e, TIMEOUT, e.offset + e.base * BLOCK)
            return False
        if self.send(op, e.ident, body):
            e.blocked = None
            return True
        if e.blocked is None:
            e.blocked = self.clock()
        return False

    def poll(self):
        """Consume ready completions, schedule ordered I/O or offer one TX frame."""
        e = self.active
        while e:
            if e.ack_due is not None and self.clock() >= e.ack_due:
                self._ack(e)
            if e.future is not None:
                if not e.future.done():
                    return
                result = e.future.result()
                e.future = None
                e.job(e, result)
                if self.active is None:
                    return
            if e.closing:
                self._submit(e, "close", e.handle, done=self._closed)
            elif e.future is not None:
                continue
            elif e.state == "OPEN_WAIT":
                if not self.send(OPENED, e.rid, e.reply):
                    return
                e.last_write = e.last_probe = self.clock()
                e.state = "ACTIVE" if e.size else "CLOSE_WAIT"
            elif e.state != "ACTIVE":
                return
            elif not e.direction:
                self._tx(e)
                if e.future is None:
                    return
            elif e.base in e.frames:
                data = e.frames[e.base][e.count % BLOCK:]
                self._submit(e, "pwrite", e.handle, e.offset + e.count, data,
                             done=self._wrote)
            else:
                return
