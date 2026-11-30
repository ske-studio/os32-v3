# 期待の出所: docs/design/tools/of_console.md §0・§2・§3・§5・§6 と末尾の確定事項。
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, closing
import http.client
import json
import os
import select
from pathlib import Path
import signal
import socket
import sys
import threading
from unittest.mock import patch
import time
from types import SimpleNamespace
from urllib.parse import urlencode
from uuid import uuid4

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main
from tests.support.ppc_vm import of_guest
from tools.of_console.journal import Journal
from tools.of_console.server import Handler
from tools.of_console.session import Session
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

    def read(self):
        if select.select([self.sock.rx], [], [], .05)[0]:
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
        for ready in (False, True):
            if ready:
                fake.peer.sendall(prompt)
                assert wait({"prompt": True}) == 200
            for line, category in [("setenv boot-device hd", "nvram"),
                                   ('" write-blocks" ih $call-method', "block-write")]:
                for allow, ref in [([], ""), (["other"], "request"), ([category], " ")]:
                    before = bytes(fake.sent)
                    code, r = send(line, allow=allow, approval_ref=ref, timeout_ms=10)
                    message = "missing approval refusal" if category in allow else f"missing {category} refusal"
                    assert code == 403 and r["reason"] and r["line"] == line and r["sent"] is False and before == fake.sent, message
        with ThreadPoolExecutor(3) as pool:
            line = "setenv boot-device hd"
            job = pool.submit(send, line, allow=["nvram"], approval_ref="request", id="same")
            assert os.read(fake.peer.rx, 1024) == line.encode()+b"\r"
            duplicate = pool.submit(send, line, id="same")
            fake.peer.sendall(b"echo ok inside\r\n0 >")
            assert wait({"text": "inside"}) == 200
            before = bytes(fake.sent)
            assert send("pwd", timeout_ms=10)[0] == 409 and before == fake.sent, "early ready"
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
    fake_test(directory)
    eof_test(directory)
    vm_test(directory)


if __name__ == "__main__":
    main(lambda config: None, verify)
