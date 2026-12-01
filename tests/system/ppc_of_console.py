# 期待の出所: docs/design/tools/of_console.md §0・§2・§3・§5・§6・§8 と末尾の確定事項。
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, closing, nullcontext
import http.client
import json
import os
import select
from pathlib import Path
import signal
import socket
import sys
import threading
from unittest.mock import Mock, patch
import time
from types import SimpleNamespace
from urllib.parse import urlencode
from uuid import uuid4

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main
from tests.support.ppc_vm import of_guest
from tools.of_console.journal import Journal
from tools.of_console.policy import denied
from tools.of_console import holder, server
from tools.of_console.server import Handler
from tools.of_console.session import PAGER_END, Session
from tools.of_console.telnet import Telnet
from tools.of_console.uart import Uart


class PipeEnd:
    def __init__(self, rx, tx):
        self.rx, self.tx = rx, tx

    def makefile(self, mode, buffering=-1):
        return os.fdopen(os.dup(self.rx), mode, buffering)

    def sendall(self, data):
        while data:
            data = data[os.write(self.tx, data):]

    def close(self):
        if self.rx is not None:
            os.close(self.rx)
            os.close(self.tx)
            self.rx = None


def stream_pair():
    try:
        listener = socket.socket()
    except PermissionError:
        rx, tx = os.pipe()
        rx2, tx2 = os.pipe()
        return PipeEnd(rx, tx2), PipeEnd(rx2, tx)
    with listener:
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        client = socket.create_connection(listener.getsockname())
        return client, listener.accept()[0]


class Client:
    """Exercise the HTTP handler over a connected local stream."""
    def __init__(self, session, directory):
        self.session = session
        self.path = directory / "http.jsonl"

    def call(self, route, discard=False, **data):
        client, server = stream_pair()
        with closing(client), closing(server):
            thread = threading.Thread(target=Handler, args=(
                server, ("local", 0), SimpleNamespace(session=self.session)))
            thread.start()
            with closing(http.client.HTTPConnection("localhost", timeout=10)) as conn:
                conn.sock = client
                if route in ("status", "read", "log"):
                    conn.request("GET", "/api/" + route + "?" + urlencode(data))
                else:
                    conn.request("POST", "/api/" + route, json.dumps(data),
                                 {"Content-Type": "application/json"})
                if discard:
                    result = None
                else:
                    reply = conn.getresponse()
                    result = reply.status, json.loads(reply.read())
            thread.join()
        with self.path.open("a") as log:
            print(json.dumps([route, data, result]), file=log)
        return result


class Fake:
    ending = b"\r"

    def __init__(self):
        rx, tx = os.pipe()
        rx2, tx2 = os.pipe()
        self.sock, self.peer = PipeEnd(rx, tx2), PipeEnd(rx2, tx)
        self.partial = False
        self.sent = bytearray()

    def ready(self, timeout):
        return bool(select.select([self.sock.rx], [], [], timeout)[0])

    def read(self):
        if select.select([self.sock.rx], [], [], 0)[0]:
            return os.read(self.sock.rx, 1024)
        return None

    def write(self, data):
        if self.partial and self.sent.endswith(b"!"):
            raise OSError("partial")
        part = data[:1] if self.partial else data
        size = os.write(self.sock.tx, part)
        self.sent.extend(part[:size])
        return size

    def decode(self, raw):
        return raw, b""

    def close(self):
        self.sock.close()


def fake_test(directory):
    fake = Fake()
    prompt = b"\r\n0 > "
    journal = Journal(directory / "fake.jsonl")
    session = Session(lambda: fake, journal, "fake", "uart")
    client = Client(session, directory)
    sid = session.generation

    def send(line, **extra):
        return client.call("send_line", session=sid, id=extra.pop("id", uuid4().hex),
                           line=line, **extra)

    def wait(match):
        return client.call("wait_for", session=sid, after=0, match=match)[0]

    try:
        fake.peer.sendall(prompt)
        assert wait({"prompt": True}) == 200
        with ThreadPoolExecutor(3) as pool:
            line = "setenv boot-device hd"
            job = pool.submit(send, line, allow=["nvram"], approval_ref="request", id="same")
            assert os.read(fake.peer.rx, 1024) == line.encode()+b"\r"
            waiting = threading.Event()
            original_wait = session.cv.wait
            def observe_wait(timeout=None):
                if threading.current_thread().name == "duplicate caller":
                    waiting.set()
                return original_wait(timeout)

            def repeat():
                threading.current_thread().name = "duplicate caller"
                return session.request("send_line", dict(session=sid, line=line, id="same"))

            with patch.object(session.cv, "wait", observe_wait):
                duplicate = pool.submit(repeat)
                assert waiting.wait(2)
            fake.peer.sendall(b"\r\n0 > echo ok inside\r\n0 >")
            assert wait({"text": "inside"}) == 200
            before = bytes(fake.sent)
            assert send("pwd", timeout_ms=10)[0] == 409 and before == fake.sent, "early ready"
            boundary = next(e["seq"] for e in journal.events if e["kind"] == "write_start")
            assert client.call("wait_for", session=sid, after=boundary, match={"prompt": True},
                               timeout_ms=10)[0] == 504
            fake.peer.sendall(b" ")
            result = job.result()
            assert result[0] == 200 and duplicate.result() == result and send(line, id="same") == result
            assert any(e.get("approval_ref") == "request" and e.get("line") == line
                       for e in journal.events if e["kind"] == "write_start")
            job = pool.submit(send, "pwd", id="lost", discard=True)
            assert os.read(fake.peer.rx, 1024) == b"pwd\r"
            fake.peer.sendall(prompt)
            assert job.result() is None
            before = bytes(fake.sent)
            assert send("pwd", id="lost")[0] == 200 and before == fake.sent
            job = pool.submit(send, '" write-blocks" ih $call-method', allow=["block-write"],
                              approval_ref="media request")
            assert os.read(fake.peer.rx, 1024) == b'" write-blocks" ih $call-method\r'
            fake.peer.sendall(prompt)
            assert job.result()[0] == 200
            before = time.monotonic()
            job = pool.submit(send, "pwd", timeout_ms=80)
            assert os.read(fake.peer.rx, 1024) == b"pwd\r"
            for _ in range(12):
                fake.peer.sendall(b".")
                time.sleep(.01)
            assert job.done() and job.result()[0] == 504 and time.monotonic()-before < 1
            assert send("pwd")[0] == 409
            fake.peer.sendall(prompt)
            while client.call("status")[1]["state"] != "ready":
                time.sleep(.01)
            assert send("boot hd")[0] == 202
            assert os.read(fake.peer.rx, 1024) == b"boot hd\r"
            before = bytes(fake.sent)
            assert send("pwd")[0] == 409 and before == fake.sent
            fake.peer.sendall(prompt)
            while client.call("status")[1]["state"] != "ready":
                time.sleep(.01)
            fake.partial = True
            result = send("!error", id="partial")
            assert result[0] == 502 and result[1]["sent"] is None
            assert send("!error", id="partial") == result
    finally:
        session.stop()
        fake.peer.close()
        journal.file.close()


def pager_test(directory):
    fake = Fake()
    with ExitStack() as stack:
        stack.callback(fake.peer.close)
        journal = Journal(directory / "pager.jsonl")
        stack.callback(journal.file.close)
        session = Session(lambda: fake, journal, "fake", "telnet")
        stack.callback(session.stop)
        client = Client(session, directory)
        sid = session.generation
        pool = stack.enter_context(ThreadPoolExecutor(1))

        def reply(key):
            return client.call("pager", session=sid, key=key)[0]

        def output(data, match):
            after = client.call("status")[1]["last_seq"]
            fake.peer.sendall(data)
            assert client.call("wait_for", session=sid, after=after, match=match)[0] == 200

        prompt = b"\r\n ok\r\n"
        more = "More [<space>,<cr>,q] ?"
        output(prompt, {"prompt": True})
        assert reply("q") == 409 and not fake.sent
        for rid, timeout, keys in [("expired", 100, "q"), ("active", 5000, " \r")]:
            job = pool.submit(client.call, "send_line", session=sid, id=rid,
                              line="printenv boot-device", timeout_ms=timeout)
            assert os.read(fake.peer.rx, 1024) == b"printenv boot-device\r"
            for key in keys:
                output(b"page\r\n  " + more[:5].encode(), {"text": more[:5]})
                output(more[5:].encode() + b"  \r\n", {"text": more[5:]})
                if rid == "expired":
                    assert job.result()[0] == 504
                assert client.call("status")[1]["pager"], "missing pager after timeout"
                before = bytes(fake.sent)
                assert reply("qq") == 400 and before == fake.sent
                assert reply(key) == 200 and os.read(fake.peer.rx, 1024) == key.encode()
                assert any(e["kind"] == "tx" and e["id"] == rid and e["text"] == key
                           for e in journal.events)
                before = bytes(fake.sent)
                assert reply(key) == 409 and before == fake.sent
            output(b"continued" + prompt, {"prompt": True})
            assert client.call("status")[1]["state"] == "ready"
            if rid == "active":
                assert job.result()[0] == 200
        # sol P2: the 1024-byte tail cut must not count as a line start.
        job = pool.submit(client.call, "send_line", session=sid, id="cut",
                          line="printenv boot-device", timeout_ms=5000)
        assert os.read(fake.peer.rx, 1024) == b"printenv boot-device\r"
        output(b"value" + b" " * 1024, {"text": "value"})
        output(more.encode(), {"text": more})
        before = bytes(fake.sent)
        assert not client.call("status")[1]["pager"], "pager at a cut, not a line start"
        assert reply("q") == 409 and before == fake.sent
        output(prompt, {"prompt": True})
        assert job.result()[0] == 200


def redraw_test(directory):
    """G4 OF 3.4f1 (2026-12-01 journal): the prompt arrives in one chunk followed by
    CR, CSI redraw sequences and BEL; the session must still become ready."""
    fake = Fake()
    with ExitStack() as stack:
        stack.callback(fake.peer.close)
        journal = Journal(directory / "redraw.jsonl")
        stack.callback(journal.file.close)
        session = Session(lambda: fake, journal, "fake", "telnet")
        stack.callback(session.stop)
        client = Client(session, directory)
        sid = session.generation
        fake.peer.sendall(b"Apple PowerMac3,3 4.4.6f2 BootROM\r\n ok\n0 > \r\x1b[4C\x1b[J\x07\r\x1b[4C")
        deadline = time.monotonic() + 5
        while client.call("status")[1]["state"] != "ready":
            assert time.monotonic() < deadline, "prompt with redraw trailer not seen"
            time.sleep(.01)
        job = ThreadPoolExecutor(1).submit(client.call, "send_line", session=sid, id="r",
                                           line="printenv boot-device", timeout_ms=5000)
        assert os.read(fake.peer.rx, 1024) == b"printenv boot-device\r"
        fake.peer.sendall(b"boot-device enet:\r\nMore [<space>,<cr>,q] ?\x07")
        while not client.call("status")[1]["pager"]:
            assert time.monotonic() < deadline + 5, "pager with redraw trailer not seen"
            time.sleep(.01)
        assert client.call("pager", session=sid, key="q")[0] == 200
        assert os.read(fake.peer.rx, 1024) == b"q"
        fake.peer.sendall(b"\r\n ok\n0 > \r\x1b[4C\x1b[J\x07")
        assert job.result()[0] == 200
    # A prompt or pager erased by the redraw is not ready / not a pager (sol, 12-01).
    for text, field in [(b"\n0 > \r\x1b[2K", "state"), (b"\n0 > \r\x1b[J", "state"),
                        (b"\n0 > \r\x1b[1C\x1b[J", "state"), (b"\n10 > \r\x1b[4C\x1b[J", "state"), (b"\r\nMore [<space>,<cr>,q] ?\r\x1b[2K", "pager"),
                        (b"\r\nMore [<space>,<cr>,q] ?\r\x1b[4C\x1b[J", "pager")]:
        assert not session.prompt_end.search(text) if field == "state" else not PAGER_END.search(text), \
            f"erased {field} accepted"


def refusal_test(directory):
    fake = Fake()
    with patch("socket.create_connection"):
        telnet = Telnet("fixture", 23)
    fake.decode = telnet.decode
    fake.ending = telnet.ending
    journal = Journal(directory / "refusals.jsonl")
    session = Session(lambda: fake, journal, "fake", "telnet")
    client = Client(session, directory)
    try:
        for ready in (False, True):
            if ready:
                fake.peer.sendall(b"\n0 > ")
                assert client.call("wait_for", session=session.generation, match={"prompt": True})[0] == 200
            for line, category in [("setenv boot-device hd", "nvram"),
                                   ('" write-blocks" ih $call-method', "block-write")]:
                for allow, ref in [([], ""), (["other"], "request"), ([category], " ")]:
                    before = bytes(fake.sent)
                    code, r = client.call("send_line", session=session.generation, id=uuid4().hex, line=line, allow=allow, approval_ref=ref, timeout_ms=10)
                    message = "missing approval refusal" if category in allow else f"missing {category} refusal"
                    assert code == 403 and r["reason"] and r["line"] == line and r["sent"] is False and before == fake.sent, message
        assert not fake.sent
    finally:
        session.stop()
        fake.peer.close()
        journal.file.close()


def ordering_test(directory, case):
    fake = Fake()
    journal = Journal(directory / (case + ".jsonl"))
    session = Session(lambda: fake, journal, "fake", "uart")
    args = dict(session=session.generation, line="boot hd", id="ordered")
    prompt = b"\r\n0 > "
    try:
        fake.peer.sendall(prompt)
        assert session.request("wait_for", dict(session=session.generation, match={"prompt": True}))[0] == 200
        if case == "tx":
            record = journal.record
            def fail_tx(sid, rid, kind, **fields):
                if kind == "tx":
                    raise OSError("tx journal failure")
                return record(sid, rid, kind, **fields)
            with patch.object(journal, "record", fail_tx):
                result = session.request("send_line", args)
            assert result[0] == 502 and result[1]["sent"] is True
            assert session.request("send_line", args) == result and fake.sent == b"boot hd\r"
            return

        taken, release = threading.Event(), threading.Event()
        read = fake.read
        def held_read():
            raw = read()
            if raw is not None:
                taken.set()
                assert release.wait(3)
            return raw

        with patch.object(fake, "read", held_read), ThreadPoolExecutor(1) as pool:
            if case == "prompt":
                fake.peer.sendall(prompt)
            else:
                fake.peer.close()
            assert taken.wait(2)
            try:
                acquired = session.cv.acquire(blocking=False)
                if acquired:
                    session.cv.release()
                assert not acquired, "receive boundary released before publication"
                job = pool.submit(session.request, "send_line", args)
            finally:
                release.set()
            code, result = job.result()
            if case == "prompt":
                assert code == 202 and session.request("status", {})[1]["state"] == "handoff"
            else:
                assert code == 503 and result["sent"] is False and not fake.sent
    finally:
        session.stop()
        fake.peer.close()
        journal.file.close()


def eof_test(directory):
    fake = Fake()
    journal = Journal(directory / "disconnect.jsonl")
    session = Session(lambda: fake, journal, "fake", "telnet")
    client = Client(session, directory)
    sid = session.generation
    try:
        fake.peer.sendall(b" ok\r\n")
        assert client.call("wait_for", session=sid, match={"prompt": True})[0] == 200
        with ThreadPoolExecutor(1) as pool:
            args = dict(session=sid, id="eof", line="pwd")
            job = pool.submit(client.call, "send_line", **args)
            assert os.read(fake.peer.rx, 1024) == b"pwd\r"
            fake.peer.close()
            result = job.result()
            assert result[0] == 502 and result[1]["sent"] is True
            assert client.call("send_line", **args) == result
            assert client.call("send_line", session=sid, id="next", line="pwd")[0] == 503
    finally:
        session.stop()
        fake.peer.close()
        journal.file.close()


def uart_disconnect_test(directory):
    for name in ("uart.in", "uart.out"):
        os.mkfifo(directory / name)
    with ExitStack() as stack:
        peer_rx = os.open(directory / "uart.in", os.O_RDONLY | os.O_NONBLOCK)
        stack.callback(os.close, peer_rx)
        journal = Journal(directory / "fifo.jsonl")
        stack.callback(journal.file.close)
        session = Session(lambda: Uart(directory), journal, "fake", "uart")
        stack.callback(session.stop)
        sid = session.generation
        with os.fdopen(os.open(directory / "uart.out", os.O_WRONLY), "wb", buffering=0) as writer:
            writer.write(b"\r\n0 > ")
            assert session.request("wait_for", dict(session=sid, match={"prompt": True}))[0] == 200
            record = journal.record

            def fail_timeout(*args, **kwargs):
                if args[2] == "timeout":
                    raise OSError("timeout journal failure")
                return record(*args, **kwargs)

            args = dict(session=sid, id="deadline", line="pwd", timeout_ms=20)
            with patch.object(journal, "record", fail_timeout):
                result = session.request("send_line", args)
            assert result[0] == 504 and result[1]["sent"] is True
            assert session.request("send_line", args) == result
            assert os.read(peer_rx, 1024) == b"pwd\r"
            after = len(journal.events)
            writer.write(b"\r\n0 > ")
            assert session.request("wait_for", dict(session=sid, after=after, match={"prompt": True}))[0] == 200
            with ThreadPoolExecutor(1) as pool:
                job = pool.submit(session.request, "send_line", dict(session=sid, id="fifo", line="pwd"))
                assert select.select([peer_rx], [], [], 2)[0] and os.read(peer_rx, 1024) == b"pwd\r"
                writer.close()
                code, result = job.result(timeout=2)
                assert code == 502 and result["sent"] is True


def telnet_test():
    with patch("socket.create_connection"):
        parser = Telnet("fixture", 23)
    wire = bytes.fromhex("ff fb 01 ff fb 01 ff fb 03 ff fb 09 ff fd 01 ff fa 18 01 ff f0")
    data, replies = bytearray(), bytearray()
    for byte in wire + b"A\r\nB\r\x00C\xff\xff":
        decoded, reply = parser.decode(bytes([byte]))
        data.extend(decoded)
        replies.extend(reply)
    assert data == b"A\nB\rC\xff"
    assert replies == bytes.fromhex("ff fd 01 ff fd 03 ff fe 09 ff fc 01")


class LocalStream(socket.socket):
    """The sandbox permits read/write on socketpairs but denies sendto/recvfrom."""
    def send(self, data):
        return os.write(self.fileno(), data)

    def recv(self, size):
        return os.read(self.fileno(), size)


def holder_short_write_test():
    listener, g4, old, new = (Mock() for _ in range(4))
    listener.accept.side_effect = [(old, None), (new, None)]
    old.recv.return_value = b"old"
    old.send.return_value = g4.send.return_value = 1
    g4.recv.side_effect = [b"prompt", b"fresh", b""]
    # First send one byte in each direction, then accept the replacement
    # while the G4 is writable. Only the untouched second output survives.
    turns = iter([([listener, g4], []), ([old], []), ([g4], [old, g4]),
                  ([listener], [g4]), ([], [new]), ([g4], [])])
    delivered = []
    def receive(data):
        delivered.append(bytes(data))
        return len(data)
    new.send.side_effect = receive

    def ready(readers, writers, errors):
        read, write = next(turns)
        return read, [sock for sock in write if sock in writers], []

    with patch.object(holder.select, "select", ready):
        holder.relay(listener, g4)
    assert g4.send.call_count == 1, "stale command sent"
    assert delivered == [b"fresh"], "partial output inherited"


def holder_full_eof_test():
    listener, g4, stalled = (Mock() for _ in range(3))
    listener.accept.return_value = stalled, None
    chunks = [b"x" * 4096] * (holder.LIMIT // 4096 + 1)
    g4.recv.side_effect = [*chunks, b""]
    def ready(readers, writers, errors):
        assert g4 in readers, "full buffer hides G4 EOF"
        return ([g4, listener] if not listener.accept.called else [g4]), [], []

    with patch.object(holder.select, "select", ready), patch.object(holder.logging, "warning") as log:
        holder.relay(listener, g4)
    log.assert_any_call("dropped %d oldest bytes", 4096)
    assert g4.recv.call_count == len(chunks) + 1


def holder_command_limit_test():
    """sol 12-01: when the G4 stops taking input, the holder stops reading the server."""
    listener, g4, client = (Mock() for _ in range(3))
    listener.accept.return_value = client, None
    client.recv.return_value = b"y" * 4096
    turns = {"n": 0}
    def ready(readers, writers, errors):
        turns["n"] += 1
        if turns["n"] == 1:
            return [listener], [], []
        if client not in readers:
            raise StopIteration  # server reads stopped: the bound held
        assert turns["n"] < holder.LIMIT // 4096 + 5, "unbounded command buffer"
        return [client], [], []   # the G4 is never writable

    with patch.object(holder.select, "select", ready):
        try:
            holder.relay(listener, g4)
        except StopIteration:
            pass
    assert client.recv.call_count == holder.LIMIT // 4096, "command buffer bound not reached"


def holder_stale_full_test():
    """sol 12-01: a server that left while its full queue waited must not reach the G4."""
    listener, g4, client = (Mock() for _ in range(3))
    listener.accept.return_value = client, None
    fills = holder.LIMIT // 4096
    client.recv.side_effect = [b"z" * 4096] * fills + [b""]   # last: peek sees EOF
    g4.recv.return_value = b""
    g4.send.side_effect = AssertionError("stale command sent after server left")
    turns = {"n": 0}
    def ready(readers, writers, errors, timeout=None):
        if timeout == 0:                       # the liveness peek
            return [client], [], []
        turns["n"] += 1
        if turns["n"] == 1:
            return [listener], [], []
        if turns["n"] <= 1 + fills:
            return [client], [], []
        if turns["n"] == 2 + fills:
            return [], [g4], []                # G4 writable again
        return [g4], [], []                    # G4 EOF ends the relay

    with patch.object(holder.select, "select", ready):
        holder.relay(listener, g4)
    assert not g4.send.called, "stale command sent after server left"


def holder_test(directory):
    # socketpair still exercises EOF, select and partial stream I/O when bind is denied.
    with ExitStack() as stack:
        def listener():
            try:
                sock = socket.create_server(("127.0.0.1", 0))
            except PermissionError:
                signal_rx, signal_tx = [stack.enter_context(s) for s in socket.socketpair()]
                pending = []

                def connect():
                    client, accepted = (LocalStream(socket.AF_UNIX, socket.SOCK_STREAM, 0, s.detach()) for s in socket.socketpair())
                    pending.append(stack.enter_context(accepted))
                    os.write(signal_tx.fileno(), b"+")
                    return client

                def accept():
                    os.read(signal_rx.fileno(), 1)
                    return pending.pop(0), None

                endpoint = SimpleNamespace(fileno=signal_rx.fileno, accept=accept)
                return endpoint, connect
            stack.enter_context(sock)
            return sock, lambda: socket.create_connection(sock.getsockname())

        firmware, dial_firmware = listener()
        local, dial_local = listener()
        wire = SimpleNamespace(create_server=lambda address: nullcontext(local),
                               create_connection=lambda address: dial_firmware())
        stack.enter_context(patch.object(holder, "socket", wire))
        worker = threading.Thread(target=holder.main, args=(["--telnet", "fixture"],), daemon=True)
        worker.start()
        assert select.select([firmware], [], [], 2)[0], "missing G4 connection"
        with closing(firmware.accept()[0]) as peer:

            def run_server(inspect):
                # Drive the CLI's actual session and handler through server shutdown.
                with patch.object(server, "ThreadingHTTPServer") as http, patch.object(
                        sys, "argv", ["server", "--holder", "127.0.0.1:8091",
                                      "--journal", str(directory / f"held-{inspect.__name__}.jsonl")]):
                    instance = http.return_value.__enter__.return_value

                    def open_backend(address, timeout):
                        assert address == ("127.0.0.1", 8091)
                        return dial_local()

                    def serve():
                        session = instance.session
                        inspect(Client(session, directory), session.generation)

                    instance.serve_forever.side_effect = serve
                    # Patch only the Telnet module, leaving the HTTP client sockets alone.
                    with patch("tools.of_console.telnet.socket",
                               SimpleNamespace(create_connection=open_backend)):
                        server.main()

            def first(client, sid):
                assert peer.send(b"\xff\xfb\x01\r\n0 > ") == 9
                assert client.call("wait_for", session=sid, match={"prompt": True})[0] == 200
                reply = bytearray()
                while len(reply) < 3:
                    assert select.select([peer], [], [], 2)[0]
                    chunk = peer.recv(3 - len(reply))
                    assert chunk
                    reply.extend(chunk)
                assert reply == b"\xff\xfd\x01"

            def restarted(client, sid):
                assert client.call("wait_for", session=sid, match={"prompt": True},
                                   timeout_ms=1500)[0] == 200, "holder lost G4 connection"
                events = client.call("read", session=sid)[1]["events"]
                assert "offline output" in "".join(e["text"] for e in events)
                assert client.call("status")[1]["state"] == "ready"

                code, result = client.call("reconnect", session=sid)
                assert code == 200 and result["session"] != sid
                assert select.select([peer], [], [], 2)[0]
                assert peer.recv(1) == b"\r" and peer.recv(1) == b"\n"
                assert peer.send(b"\r\n0 > ") == 6
                assert client.call("wait_for", session=result["session"], match={"prompt": True})[0] == 200

            run_server(first)
            assert not select.select([peer], [], [], .1)[0], "holder lost G4 connection"
            assert peer.send(b"offline output\r\n0 > ") == 20
            run_server(restarted)
            assert not select.select([firmware], [], [], 0)[0], "second G4 connection"
            peer.close()
            worker.join(2)
            assert not worker.is_alive()


def vm_test(directory):
    journal = Journal(directory / "uart.jsonl")
    with ExitStack() as stack:
        stack.callback(journal.file.close)
        vm = stack.enter_context(of_guest(directory / "first"))
        transport = lambda: Uart(path, vm)
        path = directory / "first"
        session = Session(transport, journal, "mac99", "uart")
        stack.callback(session.stop)
        client = Client(session, directory)
        sid = session.generation

        def query(line, expected):
            code, r = client.call("send_line", session=sid, id=line, line=line)
            assert code == 200, r
            events = client.call("read", session=sid, after=r["after_seq"])[1]["events"]
            text = "".join(e["text"] for e in events if e["seq"] <= r["to_seq"])
            assert expected in text and (" ok" in text or "0 > " in text), text
            return r

        assert client.call("wait_for", session=sid, match={"prompt": True}, timeout_ms=15000)[0] == 200
        first = query("printenv", "auto-boot?")
        second = query("pwd", "/chosen")
        assert second["from_seq"] > first["to_seq"]
        vm.terminate()
        vm.wait(timeout=2)
        while client.call("status")[1]["state"] != "disconnected":
            time.sleep(.01)
        with ThreadPoolExecutor(1) as pool:
            old = pool.submit(client.call, "wait_for", session=sid, match={"text": "never"}, timeout_ms=30000)
            path = directory / "second"
            vm = stack.enter_context(of_guest(path))
            # Operator confirms the restarted machine has returned to firmware.
            with closing(Uart(path, vm)) as monitor:
                observed = b""
                while not observed.endswith(b"\r\n0 > "):
                    chunk = monitor.read()
                    assert chunk != b"", "QEMU exited before OF"
                    observed += chunk or b""
            code, r = client.call("reconnect", session=sid)
            assert code == 200 and old.result()[0] == 409
            sid = r["session"]
            assert client.call("wait_for", session=sid, match={"prompt": True}, timeout_ms=15000)[0] == 200
            query("pwd", "/chosen")


def verify(config):
    signal.alarm(60)
    directory = Path("evidence/of-console")
    directory.mkdir(parents=True, exist_ok=True)
    telnet_test()
    refusal_test(directory)
    fake_test(directory)
    pager_test(directory)
    redraw_test(directory)
    for case in ("prompt", "eof", "tx"):
        ordering_test(directory, case)
    for line in (r"pwd \ setenv", '( setenv ) pwd', '." write-blocks"', 's" setenv"',
                 '" write-blocks" type'):
        assert not denied(line, [], ""), line
    # 設計 of_console.md「PM が埋めた欠け」: the method string may precede the ihandle.
    for line in ('" write" $call-method', '" write" ih $call-method', '" write" ih call-method',
                 '" write-blocks" ih call-method'):
        assert denied(line, [], ""), line
    uart_disconnect_test(directory)
    eof_test(directory)
    holder_test(directory)
    holder_short_write_test()
    holder_full_eof_test()
    holder_command_limit_test()
    holder_stale_full_test()
    vm_test(directory)


if __name__ == "__main__":
    main(lambda config: None, verify)
