"""Drive the guest Link implementation against HostAgent through pipes."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
from tests.sound.midi_host import build, main, Failure
from tests.sound.host_agent_midi import Shell, h


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "link"
        build(exe, "link.c", "sys/net/link.c", "sys/net/link_notify.c", "sys/net/bulk_rx.c", "sys/net/bulk_tx.c", "-Isys/include",
              "-Isys/net", "-Isys/kern", "-Isys/kern/irq", "-Isys/platform/powermac", "-Ilib")
        exercise(exe)


def exercise(exe):
    agent = h.HostAgent(b"abcdef", quiet=True)
    closed = []

    class Recorder(Shell):
        def call(self, op, *args):
            if op == "close":
                closed.append((tick, agent.epoch, agent.ledger.get(opened, {}).get("st")))
            return super().call(op, *args)

    agent.midi.control = shell = Recorder()
    agent.now = lambda: tick / 100
    pending, sends, releases = [], [], []
    opened = None
    tick = 0
    with subprocess.Popen(["qemu-i386", exe], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as proc:
        try:
            while raw := proc.stdout.read(4):
                size, = struct.unpack("<I", raw)
                out = h.ListSink()
                if size:
                    frame = proc.stdout.read(size)
                    op, flags, epoch, seq, ack, length, rid, sess = h.hdr_unpack(frame[14:])
                    if op == h.OP_REQUEST:
                        if frame[34:].startswith(b"os32.midi OPEN"):
                            opened = rid
                        if frame[34:].startswith(b"os32.midi SEND"):
                            sends.append(rid)
                    if op == h.OP_RELEASE and rid == opened:
                        releases.append(tick)
                    agent.handle(frame, out)
                    pending.extend(out.frames)
                else:
                    agent.tick(out)
                    pending.extend(out.frames)
                    frame = pending.pop(0) if pending else b""
                    proc.stdin.write(struct.pack("<I", len(frame)) + frame)
                    proc.stdin.flush()
                    tick += 1
                    if tick > 500:
                        raise RuntimeError("fixture stalled")
            rc = proc.wait(timeout=5)
        finally:
            if proc.poll() is None:
                proc.kill()
    print("SEND", sends, "RELEASE", releases,
          "close", closed, "epoch", agent.epoch, "commands", shell.calls)
    if rc not in (0, 1):
        raise RuntimeError(f"fixture exited with {rc}")
    if rc:
        raise Failure("MIDI Link exchange")
    if not agent.counts["no_slot"] or len(sends) < 2 or len(set(sends)) != 1:
        raise Failure("MIDI Link exchange")
    if len(releases) != 1:
        raise Failure("MIDI Link release")
    if agent.midi.owner or len(shell.calls) != 2 or shell.calls[0] != ["noteon 0 60 100"] or (
            len(shell.calls[1]) != 49 or shell.calls[1][-1] != "reset"):
        raise Failure("MIDI Link release")
    if len(closed) != 1 or closed[0][1:] != (1, "ACTIVE") or closed[0][0] - releases[0] > 200:
        raise Failure("MIDI Link release")


if __name__ == "__main__":
    main(lambda config: None, verify)
