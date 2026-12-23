"""LAN_BULK 段 8 §3. Old FD, then link boot on the same host."""
import contextlib
import errno
import io
import json
from pathlib import Path
import socket
import struct
import sys
import tempfile
import threading
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.system.lan_bulk_agent import Peer, h, main, sfs
import host_agent_service as service
import lan_bridge

HELLO = sfs.encode(sfs.T_HELLO, 0, 0, struct.pack("<HHI", 1, sfs.LAN_MAX_PAYLOAD, 7))
READ = struct.pack("<IH", 0, 512)


def path(name):
    return bytes([len(name)]) + name


class Boot(Peer):
    def __init__(self, agent, other):
        self.agent = agent
        self.out = h.ListSink()
        self.sess = self.epoch = 0
        self.connect()
        assert not other.established and not other.counts["hello"]

    def call(self, rid, frame):
        self.send(h.OP_REQUEST, rid, b"SFS CALL %d" % len(frame))
        self.send(h.OP_WDATA, rid, frame, seq=1)
        status, length = struct.unpack("<HI", self.take(h.OP_RESPONSE, rid))
        assert status == 200 and length
        self.send(h.OP_WINDOW, rid, struct.pack("<H", 16))
        data = self.take(h.OP_DATA, rid)
        assert len(data) == length
        self.release(rid)
        return sfs.try_frame(data, 0, sfs.LAN_MAX_PAYLOAD)[2]


def rescue(agent, other):
    bridge = lan_bridge.Bridge(None, None)

    def exchange(frame, dst=agent.mac, silent=False):
        packet = dst + b"peer00\x88\xb5" + frame
        assert bridge.accept(packet), "bridge dropped SFS"
        out = h.ListSink()
        other.handle(packet, out)
        assert not out.frames and not other.ledger, "foreign peer answered"
        if other.sfs_link:
            raw = other.sfs_link.raw
            assert not raw.server.sid and not raw.high_seq and raw.last_request is None
        agent.handle(packet, out)
        if silent:
            assert not out.frames
            return
        assert len(out.frames) == 1, "raw response missing"
        reply = out.frames[0]
        assert bridge.accept(reply) and reply[:12] == b"peer00" + agent.mac
        return sfs.try_frame(reply, 14, sfs.LAN_MAX_PAYLOAD)[2]

    sid = exchange(HELLO, b"\xff" * 6).sid
    assert sid
    seq = 0

    def request(op, body, status=0):
        nonlocal seq
        seq += 1
        frame = sfs.encode(op, sid, seq, body)
        reply = exchange(frame)
        assert reply.seq == seq and reply.type == op | sfs.T_RESP
        assert struct.unpack_from("<i", reply.payload)[0] == status
        return reply.payload[4:]

    name = path(b"/boot")
    assert request(sfs.T_STAT, name)
    assert b"boot" in request(sfs.T_LIST, bytes(4) + path(b"/"))
    assert request(sfs.T_READ, READ + name, 3) == b"old"
    (Path(agent.file_root) / "boot").write_bytes(b"new")
    replay = exchange(sfs.encode(sfs.T_READ, sid, seq, READ + name))
    assert replay.payload[4:] == b"old"
    request(sfs.T_WRITE, bytes(5) + name + b"x", sfs.ERR_ROFS)
    exchange(sfs.encode(sfs.T_DUMP, sid, seq + 1, b"x"), silent=True)
    prefix = b"/.os32-manifest/"
    desc = request(sfs.T_READ, READ + path(prefix + b"new"), 32)
    assert desc[:4] == b"HMD1"
    token = desc[8:24].hex().encode()
    for _ in range(100):
        desc = request(sfs.T_READ, READ + path(prefix + b"status/" + token), 32)
        if desc[6:8] == b"\x01\x00":
            break
    size = struct.unpack_from("<I", desc, 24)[0]
    data = request(sfs.T_READ, READ + path(prefix + b"data/" + token), size)
    assert data.startswith(b"HMT1") and b"boot" in data

    # Reboot the guest. Both agents see the same link HELLO.
    handle = agent.handle

    def broadcast(frame, out):
        ignored = h.ListSink()
        other.handle(frame, ignored)
        assert not ignored.frames and not other.ledger
        handle(frame, out)

    with patch.object(agent, "handle", broadcast):
        peer = Boot(agent, other)
    assert not agent.sfs_link.server.sid, "shared SFS server"
    hello = peer.call(1, HELLO)
    reply = peer.call(2, sfs.encode(sfs.T_READ, hello.sid, 1, READ + name))
    assert reply.payload == struct.pack("<i", 3) + b"new"


class Port:
    """NIC の口の差し替え。AF_PACKET と同じく 1 回の recv が 1 枠。権限は要らない。"""
    iface, mac = "test", b"nic000"

    def __init__(self, sock):
        self.sock, self.fail = sock, []

    def send(self, frame):
        if self.fail:
            raise self.fail.pop()
        self.sock.send(frame)


def direct(root):
    """host_agent.md「NIC を直に持つ口」: the agent on the NIC port, without the relay."""
    near, far = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    stream = h.NicStream(Port(near))
    for n in range(10):
        far.send(bytes([n]) * 20)
    with patch.object(h, "NIC_TURN_FRAMES", 4):
        turns = [len(stream.recv_frames()) for _ in range(4)]
    assert turns == [4, 4, 2, 0], "turn cap"
    stream.send(b"x" * 20)
    assert far.recv(100) == b"x" * 20 + bytes(40), "short frame"

    agent = h.HostAgent(b"host00", peer=b"peer00", file_root=str(root), quiet=True)
    port = Port(near)
    polls = []
    agent.operator_socket = SimpleNamespace(fileno_list=lambda: [], poll=polls.append)
    args = SimpleNamespace(pcap=None, mac=h.mac_str(agent.mac), once=True, iface="test",
                           unix=None, connect=None)
    far.settimeout(2)
    seen = []

    def ask(frame, dst=agent.mac):
        far.send(dst + b"peer00\x88\xb5" + frame)
        reply = far.recv(2000)
        assert len(reply) >= 60 and reply[:12] == b"peer00" + agent.mac
        return sfs.try_frame(reply, 14, sfs.LAN_MAX_PAYLOAD)[2]

    def guest():
        try:
            sid = ask(HELLO, b"\xff" * 6).sid
            stat = sfs.encode(sfs.T_STAT, sid, 1, path(b"/boot"))
            port.fail.append(OSError(errno.ENOBUFS, "no buffer"))
            far.send(agent.mac + b"peer00\x88\xb5" + stat)
            far.settimeout(0.3)
            try:
                far.recv(2000)
                seen.append("reply after failed send")
            except socket.timeout:
                pass
            far.settimeout(2)
            assert ask(stat).type == sfs.T_STAT | sfs.T_RESP    # the agent went on
            seen.append("done")
        finally:
            far.close()

    worker = threading.Thread(target=guest)
    text = io.StringIO()
    try:
        with patch.object(h, "open_nic", return_value=port), contextlib.redirect_stdout(text):
            worker.start()
            assert h.serve(args, agent) == 0
    finally:
        worker.join()
        agent.close_files()
    text = text.getvalue()
    assert seen == ["done"], "tx error stopped the agent"
    assert "NIC への送信に失敗" in text, "tx error stopped the agent"
    assert "WARNING: --mac" in text and polls


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "root"
        root.mkdir()
        (root / "boot").write_bytes(b"old")
        cfg = Path(tmp) / "agent.json"
        settings = {"backend": "bridge", "iface": "test", "root": str(root),
                    "peer": h.mac_str(b"peer00"), "allow-write": False,
                    "state-dir": tmp, "frame-endpoint": "127.0.0.1:8026",
                    "operator-endpoint": "127.0.0.1:8027"}
        cfg.write_text(json.dumps(settings))
        other = h.HostAgent(b"host00", peer=b"peer01", file_root=tmp, quiet=True)

        def check(args, agent):
            summary = operator.call_args.args[2]()["config"]
            assert summary["root"] == str(root)
            if not settings.get("iso"):
                assert agent.iso is None
                assert not summary["allow_write"]
                rescue(agent, other)
            else:
                assert agent.iso == tmp + "/new.iso"
                assert summary["allow_write"] and agent.allow_write == ("a", "b"), "write override"

        with patch.object(h, "OperatorSocket") as operator, patch.object(h, "serve", check), \
                patch.object(h.signal, "signal"):
            try:
                with patch.object(sys, "argv", ["agent", "--config", str(cfg), "--quiet",
                                               "--mac", h.mac_str(b"host00")]):
                    h.main()
            finally:
                other.close_files()
            settings.update({"midi": True, "root": tmp, "allow-write": True, "iso": tmp + "/old.iso"})
            cfg.write_text(json.dumps(settings))
            argv = ["service", "--lock-dir", tmp, "--config", str(cfg), "--root", str(root), "--iso",
                    tmp + "/new.iso", "--allow-write", "a", "--allow-write", "b"]
            with patch.object(sys, "argv", argv), patch.object(service, "run_midi") as run, \
                    patch.object(Path, "read_text", return_value=h.mac_str(b"host00")):
                service.main()
            (agent_cmd,), _ = run.call_args.args     # no relay process beside the agent
            assert agent_cmd[agent_cmd.index("--iface") + 1] == "test"
            lock = next(Path(tmp).glob("os32-host-agent-*.lock"))
            assert lock.stat().st_mode & 0o777 == 0o666  # shared by the unit's user and root
            with patch.object(sys, "argv", agent_cmd[1:]):
                h.main()
        direct(root)


if __name__ == "__main__":
    main(lambda config: None, verify)
