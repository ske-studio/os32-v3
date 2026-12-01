"""Serialize firmware input while allowing independent observers."""
import re
import threading
import time
import uuid

from .policy import denied

PROMPT = re.compile(rb"(?:\r?\n[0-9]+ > |(?:^|\n) ok\r?\n)")
# G4 OF 3.4f1 redraws the line after a prompt with exactly these (12-01 journal):
# BEL, CR, and CR ESC[4C (back past the 4-byte "0 > ") optionally followed by ESC[J.
# A bare erase (CR ESC[J, ESC[2K ...) would remove the prompt and is not accepted.
TRAILER = rb"(?:\x07|\r)*"
# The redraw is only valid after a single-digit prompt: ESC[4C is exactly "N > ".
REDRAW_END = rb"\r?\n[0-9] > (?:\x07|\r\x1b\[4C(?:\x1b\[J)?|\r)*\Z"


PAGER_END = re.compile(rb"(?:^|[\r\n])[ \t]*More \[<space>,<cr>,q\] \?[ \t\r\n\x07]*\Z")


def integer(value, low, high=None):
    if type(value) is not int or value < low or (high is not None and value > high):
        raise ValueError("integer out of range")
    return value


class Session:
    def __init__(self, factory, journal, target, backend):
        self.factory, self.journal = factory, journal
        self.target, self.backend = target, backend
        prompt = rb"\r?\n[0-9]+ > " if backend == "uart" else PROMPT.pattern
        self.prompt_end = re.compile(rb"(?:" + prompt + TRAILER + rb"\Z|" + REDRAW_END + rb")")
        self.cv = threading.Condition()
        self.lifecycle = threading.Lock()
        self.reader = None
        self.generation = None
        self.connect(False)

    def log(self, kind, **fields):
        return self.journal.record(self.generation, self.pending, kind, **fields)

    def stop(self):
        with self.cv:
            self.stopping = True
            self.state = "disconnected"
            self.cv.notify_all()
        if self.reader:
            self.reader.join()
            self.reader = None
        if self.transport:
            self.transport.close()
            self.transport = None

    def connect(self, sync):
        with self.cv:
            self.generation = uuid.uuid4().hex
            self.results = {}
            self.pending = None
            self.active_deadline = None
            self.state = "syncing"
            self.stopping = False
            self.transport = None
            self.tail = b""
            self.tail_line_start = True
            self.prompts = {}
            try:
                self.transport = self.factory()
                if sync:
                    self.write(self.transport.ending)
            except OSError:
                self.state = "disconnected"
                if self.transport:
                    self.transport.close()
                    self.transport = None
            else:
                self.reader = threading.Thread(target=self.receive, daemon=True)
                self.reader.start()
            self.cv.notify_all()

    def write(self, data, result=None):
        while data:
            count = self.transport.write(data)
            if not count:
                raise OSError("short write")
            if result is not None and count == len(data):
                result["sent"] = True
            self.log("tx", raw=data[:count], text=data[:count].decode("ascii", "replace"))
            data = data[count:]

    def finish(self, code, **fields):
        rid = self.pending
        result = self.results[rid]
        result.update(fields)
        result["code"] = code
        self.cv.notify_all()

    def receive(self):
        transport = self.transport
        while True:
            # Block without the lock so expiring waiters and HTTP requests can run.
            try:
                transport.ready(.05)
            except (OSError, ValueError):
                pass
            with self.cv:
                try:
                    if self.stopping:
                        self.disconnect()
                        return
                    raw = transport.read()
                    if raw is None:
                        continue
                    if not raw:
                        self.disconnect()
                        return
                    data, reply = self.transport.decode(raw)
                    seq = self.log("rx", raw=raw, text=data.decode("latin1"))
                    if reply:
                        self.write(reply)
                    if data:
                        self.tail += data
                        if self.pending:
                            result = self.results[self.pending]
                            if "code" not in result:
                                if result["from_seq"] is None:
                                    result["from_seq"] = seq
                                result["to_seq"] = seq
                        if match := self.prompt_end.search(self.tail):
                            self.prompts[seq] = match.end() - match.start()
                            if self.pending and "code" not in self.results[self.pending]:
                                if self.active_deadline is not None and time.monotonic() >= self.active_deadline:
                                    try:
                                        self.log("timeout")
                                    except OSError:
                                        pass
                                    self.finish(504, error="timeout")
                                else:
                                    self.finish(200, completion="prompt")
                            self.pending = None
                            self.state = "ready"
                        elif (match := PAGER_END.search(self.tail)) and (
                                match.start() > 0 or self.tail[:1] in (b"\r", b"\n")
                                or self.tail_line_start):
                            self.state = "pager"
                        elif self.state == "pager":
                            self.state = "waiting"
                        if len(self.tail) > 1024:
                            # ^ in PAGER_END must mean a real line start, not the cut point.
                            self.tail_line_start = self.tail[-1025:-1024] in (b"\r", b"\n")
                            self.tail = self.tail[-1024:]
                    self.cv.notify_all()
                except OSError:
                    self.disconnect()
                    return

    def disconnect(self):
        if self.transport:
            self.transport.close()
            self.transport = None
        self.state = "disconnected"
        if self.stopping:
            self.cv.notify_all()
            return
        try:
            self.log("eof")
        except OSError:
            pass
        if self.pending and "code" not in self.results[self.pending]:
            self.finish(502, error="eof")
        self.pending = None
        self.cv.notify_all()

    def changed(self, previous):
        return 409, dict(error="session_changed", session=self.generation,
                         previous=previous, sent=False)

    def send(self, p, deadline):
        rid, line = p.get("id"), p.get("line")
        if not isinstance(rid, str) or not rid:
            raise ValueError("id")
        if rid in self.results:
            result = self.results[rid]
        else:
            if not isinstance(line, str) or not re.fullmatch("[ -~]{1,1024}", line) or not line.strip():
                raise ValueError("line")
            allow, ref = p.get("allow", []), p.get("approval_ref", "")
            if (not isinstance(allow, list) or not all(isinstance(item, str) for item in allow)
                    or not isinstance(ref, str)):
                raise ValueError("approval")
            reasons = denied(line, allow, ref)
            result = dict(id=rid, line=line, session=self.generation, sent=False)
            self.results[rid] = result
            try:
                self.journal.record(self.generation, rid, "policy", line=line, approval_ref=ref,
                                    reason=", ".join(reasons), sent=False)
            except OSError:
                result.update(code=500, error="journal")
                return 500, {k: v for k, v in result.items() if k != "code"}
            if reasons:
                result.update(code=403, reason=", ".join(reasons), error="policy_denied")
            elif self.state != "ready":
                result.update(code=503 if self.state == "disconnected" else 409, error=self.state)
            else:
                self.pending = rid
                self.active_deadline = deadline
                self.tail = b""
                self.tail_line_start = True
                result.update(after_seq=len(self.journal.events), from_seq=None, to_seq=None)
                try:
                    self.log("write_start", line=line, approval_ref=ref)
                    result["sent"] = None
                    self.write(line.encode() + self.transport.ending, result)
                    self.log("write_complete")
                    self.state = "waiting"
                    if line.split()[0].lower() == "boot":
                        self.state = "handoff"
                        self.finish(202, completion="handoff_pending")
                except OSError:
                    try:
                        self.log("write_failed", sent=result["sent"])
                    except OSError:
                        pass
                    self.finish(500 if result["sent"] is False else 502, error="write_failed")
                    self.state = "disconnected"
                    self.stopping = True
                    self.pending = None
        while "code" not in result:
            if p["session"] != self.generation:
                return 409, dict(self.changed(p["session"])[1], sent=result["sent"])
            if self.pending != rid or self.stopping:
                self.cv.wait()
                continue
            remaining = self.active_deadline - time.monotonic()
            if remaining > 0:
                self.cv.wait(remaining)
                continue
            try:
                self.log("timeout")
            except OSError:
                pass
            self.finish(504, error="timeout")
        return result["code"], {k: v for k, v in result.items() if k != "code"}

    def request(self, route, p):
        if route == "reconnect":
            with self.lifecycle:
                if p.get("session") != self.generation:
                    return self.changed(p.get("session"))
                self.stop()
                self.connect(True)
                return 200, dict(session=self.generation, state=self.state)
        with self.cv:
            if route == "status":
                return 200, dict(session=self.generation, state=self.state, pending=self.pending,
                                 pager=self.state == "pager", backend=self.backend, target=self.target, last_seq=len(self.journal.events))
            after = integer(p.get("after", 0), 0)
            if route == "log":
                limit = integer(p.get("limit", 100), 1, 500)
                events = self.journal.events[after:after+limit]
                return 200, dict(events=events, next=events[-1]["seq"] if events else after)
            if p.get("session") != self.generation:
                return self.changed(p.get("session"))
            if route == "pager":
                key = p.get("key")
                if key not in ("q", " ", "\r"):
                    raise ValueError("key")
                if self.state != "pager":
                    return 409, dict(error=self.state, sent=False)
                self.tail = b""
                self.tail_line_start = True
                try:
                    self.write(key.encode("ascii"))
                except OSError:
                    if self.pending and "code" not in self.results[self.pending]:
                        self.finish(502, error="write_failed")
                    self.pending = None
                    self.state = "disconnected"
                    self.stopping = True
                    return 502, dict(error="write_failed")
                self.state = "waiting"
                return 200, dict(sent=True)
            deadline = time.monotonic() + integer(p.get("timeout_ms", 5000), 1, 120000)/1000
            if route == "send_line":
                return self.send(p, deadline)
            if route == "wait_for":
                match = p.get("match")
                if match == {"prompt": True}:
                    pattern = None
                elif isinstance(match, dict) and set(match) == {"text"} and isinstance(match["text"], str) and match["text"]:
                    pattern = re.compile(re.escape(match["text"].encode()))
                else:
                    raise ValueError("match")
            elif route != "read":
                return 404, dict(error="unknown route")
            while True:
                if self.generation != p["session"]:
                    return self.changed(p["session"])
                events = [e for e in self.journal.events[after:]
                          if e["session"] == self.generation and e["kind"] == "rx"]
                if route == "read":
                    return 200, dict(events=events, next=events[-1]["seq"] if events else after)
                if pattern is None:
                    size = 0
                    for e in events:
                        size += len(e["text"])
                        if e["seq"] in self.prompts and self.prompts[e["seq"]] <= size:
                            return 200, dict(matched=True, seq=e["seq"], offset=len(e["text"]))
                found = pattern and pattern.search(b"".join(e["text"].encode("latin1") for e in events))
                if found:
                    offset = found.end()
                    for e in events:
                        if offset <= len(e["text"]):
                            return 200, dict(matched=True, seq=e["seq"], offset=offset)
                        offset -= len(e["text"])
                if time.monotonic() >= deadline:
                    return 504, dict(matched=False, seq=len(self.journal.events))
                self.cv.wait(max(0, deadline-time.monotonic()))
