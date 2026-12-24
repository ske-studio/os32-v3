"""Host MIDI over the 7450 HDD shell and a local Link peer."""
from pathlib import Path
import os
import select
import struct
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.sound.host_agent_midi import Shell
from tests.support.media import Failure, PPC_MAKE, main, make, ppc_output
from tests.support.ppc_hdd_install import PROMPT, disk_drive, exit_status, observe
from tests.support.ppc_peer import HostAgent
from tests.support.ppc_sndl_root import sound_disk
from tests.support.ppc_vm import guest, remaining

PHRASE = "b000002000c0109045643c5a405a435ab0407fe00050"
USAGE = "usage: sndl_test midi 0 [close|reset|exit|stop|fault]"


def build(config):
    pass  # Rebuild the HDD kernel in verify, including after owner-exit mutation.


def diagnostic(vm, op, args, expected, status):
    label = args.replace(" ", "-")
    vm.keys("sndl", vm.deadline)
    vm.key("tab", (), vm.deadline)
    vm.key("backspace", (), vm.deadline)
    vm.keys(" " + args, vm.deadline)
    echo = PROMPT + " sndl_test " + args
    observe(vm, label + "-input", lambda s: s.endswith(echo), op)
    vm.keys("\n", vm.deadline)
    display = observe(vm, label, lambda s: echo + "\n" in s and s.endswith(PROMPT), op)
    output = display.rsplit(echo + "\n", 1)[1].removesuffix(PROMPT).strip()
    if output != expected:
        raise Failure(f"{args}: {output!r}")
    exit_status(vm, op, status)


class MidiPeer:
    """QEMU filter-redirector carries Ethernet frames with a BE length over pipes."""

    def __init__(self, vm, rx, tx):
        self.vm = vm
        self.rx, self.tx = rx, tx
        self.pending = bytearray()
        self.agent = HostAgent(bytes.fromhex("02005e000001"), state_dir=str(vm.directory),
                               quiet=True, allow_net=False, file_root=str(vm.directory))

    def send(self, frame):
        self.tx.write(struct.pack(">I", len(frame)) + frame)

    def pump(self):
        remaining(self.vm.deadline)
        while select.select([self.rx], [], [], 0)[0]:
            self.pending.extend(self.rx.read(65536))
            while len(self.pending) >= 4:
                end = 4 + struct.unpack_from(">I", self.pending)[0]
                if len(self.pending) < end:
                    break
                self.agent.handle(bytes(self.pending[4:end]), self)
                del self.pending[:end]
        self.agent.tick(self)
        self.vm.pump(0)


def exercise(vm, op):
    agent = op.agent
    requests = {}
    releases = []
    request, release = agent._on_request, agent._on_release

    def record(rid, seq, payload, out):
        if payload.startswith(b"os32.midi "):
            requests[rid] = payload.decode().split()[1:]
        request(rid, seq, payload, out)

    def released(rid, out):
        if rid in requests:
            releases.append(rid)
        release(rid, out)

    agent._on_request, agent._on_release = record, released
    while agent.notifier.confirmed is None:
        op.pump()
        time.sleep(.005)
    observe(vm, "prompt", lambda s: s.endswith(PROMPT), op)
    for args in ("midi", "midi 00", "midi 0 unknown", "midi 0 close extra"):
        diagnostic(vm, op, args, USAGE, 1)
        if requests:
            raise Failure(f"unexpected MIDI request: {requests}")
    diagnostic(vm, op, "midi 0", "MIDI 0 unavailable (Host MIDI)", 1)
    if list(requests.values()) != [["PROBE"]]:
        raise Failure(f"absent probe: {requests}")

    agent.midi.control = Shell()
    for mode in ("exit", "close"):
        requests.clear()
        releases.clear()
        args = "midi 0 exit" if mode == "exit" else "midi 0"
        diagnostic(vm, op, args, "MIDI 0 OPEN\nMIDI 0 PASS", 0)
        print(mode, requests, releases)
        if len(requests) < 3:
            raise Failure(f"incomplete MIDI sequence: {requests}")
        probe, opened, *_ = requests
        if probe.to_bytes(4, "little") == probe.to_bytes(4, "big"):
            raise Failure("symmetric PROBE rid")
        token = f"{probe:08x}"
        expected = [["PROBE"], ["OPEN", token], ["SEND", token, PHRASE]]
        if mode == "close":
            expected.append(["CLOSE", token])
        if list(requests.values()) != expected:
            raise Failure(f"MIDI sequence: {requests}")
        if opened not in releases:
            raise Failure(f"missing {mode} OPEN RELEASE")
        if agent.midi.owner:
            raise Failure("MIDI still owned")


def verify(config):
    product = ppc_output(config)
    make(*PPC_MAKE, "IMAGE=" + config, *(str(product / name) for name in (
        "hdd/LOADER.ELF", "hdd/PRODUCT.ELF", "root-manifest.json",
        "user/libos32snd.shlib", "user/diag/sndl_test.bin")))
    with tempfile.TemporaryDirectory(dir=".") as tmp:
        directory = Path(tmp)
        app = product / "user/diag/sndl_test.bin"
        disk = sound_disk(product, directory, product / "user/libos32snd.shlib", app, app)
        devices = [*disk_drive(disk), "-nic", "none", "-usb", "-device", "usb-kbd",
                   "-device", "sungem,netdev=lan,mac=52:54:00:12:34:56",
                   "-netdev", "hubport,id=lan,hubid=0",
                   "-prom-env", "boot-args=os32-lan-peer=02:00:5e:00:00:01"]
        for name, direction in (("rx", "outdev"), ("tx", "indev")):
            for suffix in (".in", ".out"):
                os.mkfifo(directory / (name + suffix))
            devices += ["-chardev", f"pipe,id={name},path={directory/name}",
                        "-object", f"filter-redirector,id=f{name},netdev=lan,queue={name},{direction}={name}"]
        with (directory / "rx.out").open("r+b", buffering=0) as rx, (
                directory / "tx.in").open("r+b", buffering=0) as tx, guest(
                None, "7450", directory, devices=devices, deadline=time.monotonic() + 150,
                boot_device=r"hd:2,\LOADER.ELF", elf=directory / "PRODUCT.ELF") as vm:
            vm.wait(lambda s: None if "Loading /sys/shell.bin" in s else "HDD shell")
            exercise(vm, MidiPeer(vm, rx, tx))


if __name__ == "__main__":
    main(build, verify)
