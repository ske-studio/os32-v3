"""LAN_STREAM_DESIGN §2. Exercise the resident shell on both G4 CPUs."""
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, require
from tests.support.ppc_fixture import link_media
from tests.support.ppc_peer import network, peer
from tests.support.ppc_vm import guest
from tests.system.ppc_link_session import check
import host_bulk
from host_agent import ETH_HDR, LINK_ETHERTYPE, LINK_HDR, hdr_unpack
import serialfs_host as sfs


def exercise(vm, op):
    counts = dict(open=0, read=0, write=0)
    pause = False
    stopped = []   # guest tick at each S_OPEN that reached the stopped agent
    silent = []    # its rid
    deadline = vm.deadline

    def tick():
        return vm.word("tick_count", 0, deadline)

    def observe():
        bulk = op.agent._on_bulk
        service = op.agent._service_sfs

        def request(code, flags, rid, seq, ack, payload):
            if code == host_bulk.S_OPEN:
                counts["open"] += 1
                if pause:
                    stopped.append(tick())
                    silent.append(rid)
                    op.enabled = False
                    return
            bulk(code, flags, rid, seq, ack, payload)

        def call(rid, entry, out):
            if len(entry["got"]) == entry["decl"]:
                parsed = sfs.try_frame(entry["got"], 0, sfs.LAN_MAX_PAYLOAD)
                check(parsed[0] == "frame", "invalid SFS CALL")
                counts["read"] += parsed[2].type == sfs.T_READ
                counts["write"] += parsed[2].type == sfs.T_WRITE
                check(not counts["read"] and not counts["write"], "legacy SFS data transfer")
            service(rid, entry, out)

        op.agent._on_bulk = request
        op.agent._service_sfs = call

    def listen():
        # Peer.pump drops every frame while the agent is stopped. Count the
        # S_OPEN retransmissions there: their number is fixed by R9, not by time.
        receive = op.io.receive

        def frame():
            data = receive()
            if (not op.enabled and len(data) >= ETH_HDR + LINK_HDR and
                    int.from_bytes(data[12:14], "big") == LINK_ETHERTYPE):
                code, _, _, _, _, _, rid, _ = hdr_unpack(data[ETH_HDR:])
                if code == host_bulk.S_OPEN:
                    stopped.append(tick())
                    silent.append(rid)
            return data

        op.io.receive = frame
        return receive

    def submit(line):
        op.wait(lambda: op.agent.established and op.operator.ready and
                op.operator.ready["mode"] == "cui", deadline, "missing READY")
        return op.submit(line, deadline)

    def copy(name):
        line = f"cp /host/{name} /host/out/{name}"
        op.expect_once(*submit(line), b"", deadline)
        check((op.root / name).read_bytes() == (op.root / "out" / name).read_bytes(),
              f"copy mismatch {name}")

    observe()
    (op.root / "out").mkdir()
    for size in (1, 1024, 1025, 4 * 1024 * 1024):
        name = f"f{size}"
        (op.root / name).write_bytes((bytes(range(251)) * (1 + size // 251))[:size])
        copy(name)

    # Stop dispatch at the first S_OPEN: the read-only open itself (§2-4 R9).
    # Resync can make OUT return immediately, so FREEZE may already have ended.
    # The exact 930 ms is held by lan_bulk_link and lan_bulk_vfs on a model
    # clock. Here the guest sends the five S_OPEN of R9, resyncs once at
    # 93-97 ticks (steady under host load), prints and returns. Printing and
    # leaving the command stretch with the load, so only record that part.
    resyncs = vm.word("link_resyncs", 0, deadline)
    receive = listen()
    pause = True
    pending = submit("cp /host/f1 /tmp/lost")
    gave_up = []

    def returned():
        # Read completion first: the resync precedes it, so it cannot be missed.
        done = stopped and vm.word("g_capture", 0, deadline) != 1
        if stopped and not gave_up and vm.word("link_resyncs", 0, deadline) != resyncs:
            gave_up.append(tick())
        return done

    op.wait(returned, deadline, "missing command completion with agent stopped")
    elapsed = (tick() - stopped[0]) % 2**32
    resynced = (vm.word("link_resyncs", 0, deadline) - resyncs) % 2**32
    op.io.receive = receive
    phases = dict(opens=[(t - stopped[0]) % 2**32 for t in stopped], rids=silent,
                  resync=[(t - stopped[0]) % 2**32 for t in gave_up], done=elapsed)
    vm.record("silent open", phases)
    check(90 <= phases["resync"][0] <= 120, f"gave up at an unexpected guest tick: {phases}")
    check(len(silent) == 5 and len(set(silent)) == 1, f"S_OPEN sends before HOSTDOWN: {phases}")
    check(resynced == 1, f"{resynced} resyncs for one silent open: {phases}")
    pause = False
    op.enabled = True
    op.expect_once(*pending, b"cp: cannot open '/host/f1': Host is down\n", deadline)
    op.restart()
    observe()
    (op.root / "out" / "f1025").unlink()
    copy("f1025")
    vm.record("bulk transfer", dict(counts, timeout_ticks=elapsed, silent_opens=len(silent)))
    check(counts["open"] > 0 and not counts["read"] and not counts["write"], str(counts))


def verify():
    iso, _ = link_media()
    for cpu in ("7450", "7455"):
        directory = Path("evidence") / cpu
        directory.mkdir(parents=True)
        with network(icount=False) as (io, devices), (directory / "qemu.stderr").open("wb") as err:
            with guest(iso, cpu, directory, devices=devices, deadline=time.monotonic()+360,
                       stderr=err, interactive=True) as vm:
                vm.network = io
                with peer(vm, directory, allow_write=("out",)) as op:
                    exercise(vm, op)
                vm.diagnose()


if __name__ == "__main__":
    try:
        if sys.argv[2] == "build":
            require(Path("tests/support/fixtures/ppc_link/flow.inc"))
        else:
            verify()
    except (Failure, subprocess.CalledProcessError) as exc:
        print(exc)
        sys.exit(1)
    except OSError as exc:
        print(exc)
        sys.exit(2)
