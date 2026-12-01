"""Exercise the distribution ISO through the host operator CLI."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, make, ppc_build, ppc_output
from tests.support.ppc_peer import network, peer
from tests.support.ppc_vm import guest

SOURCE = Path("userland/shell/rshell_lan.c")
BASELINE = Path("rshell-source.sha256")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def ready_before(events, boot_id, generation, cli_start):
    for event in reversed(events):
        if (event["parts"][:4] == ["RSH", "READY", boot_id, "cui"]
                and event["status"] == 200 and event["generation"] == generation and event["at"] < cli_start):
            return event
    raise Failure("missing cui READY")


def command(op, line, directory, label=None):
    addr, port = op.socket.listener.getsockname()
    argv = [sys.executable, "-B", "tools/rshell.py", "--endpoint", f"{addr}:{port}",
            "--transport", "lan", "--timeout", "25", "cmd", line]
    with (directory / ((label or line) + ".stdout")).open("wb") as out, (
            directory / ((label or line) + ".stderr")).open("wb") as err:
        with subprocess.Popen(argv, stdout=out, stderr=err) as proc:
            try:
                op.wait(lambda: proc.poll() is not None, time.monotonic() + 35, "CLI timeout")
            finally:
                if proc.poll() is None:
                    proc.kill()
    return proc.returncode, (directory / ((label or line) + ".stdout")).read_bytes()


def boot(cpu, prefix, iso, metadata):
    directory = Path("evidence") / cpu / "powermac"
    with network() as (io, devices), guest(iso, cpu, directory, devices=devices,
                                           deadline=time.monotonic() + 150) as vm:
        # Attach the operator only after the resident shell starts.
        vm.wait(lambda text: None if "Loading /sys/shell.bin" in text else "shell startup")
        vm.network = io
        with peer(vm, directory) as op:
            op.wait(lambda: op.agent.established, time.monotonic() + 30, "missing HELLO")
            op.wait(lambda: op.operator.ready and op.operator.ready["mode"] == "cui",
                    time.monotonic() + 30, "missing cui READY")
            boot_id = op.operator.ready["boot"]
            generation = op.operator.generation
            records = []
            for line in ("ver", "ls"):
                rid = f"{op.operator.next_id:08x}"
                cli_start = time.monotonic()
                ready = ready_before(op.events, boot_id, generation, cli_start)
                rc, stdout = command(op, line, directory)
                if op.operator.next_id != int(rid, 16) + 1:
                    raise Failure(f"CLI did not submit {line}")
                # Keep polling after CLI exit to catch a redelivered OUT.
                until = time.monotonic() + 3
                op.wait(lambda: time.monotonic() >= until, vm.deadline, "OUT settlement")
                events = op.outputs(rid, generation)
                if not events:
                    raise Failure(f"missing {line} OUT")
                if len(events) != 1:
                    raise Failure(f"multiple {line} OUT")
                event = events[0]
                body = b"> " + line.encode() + b"\n" + stdout + b"\x04"
                if (rc or event["parts"][2:] != [boot_id, rid, "0", str(len(body))]
                        or bytes.fromhex(event["body"]) != body):
                    raise Failure(f"incomplete {line} result (CLI exit {rc})")
                if line == "ver":
                    commit = re.search(rb"(?m)^\s*Commit: ([0-9a-f]{7,40})$", stdout)
                    if not commit or not metadata["sha"].startswith(commit[1].decode()):
                        raise Failure("ver candidate mismatch")
                    if not re.search(rb"\bPVR=" + prefix + rb"[0-9a-fA-F]{4}\b", stdout):
                        raise Failure("ver PVR mismatch")
                elif not {b"SYS/", b"SBIN/"}.issubset(stdout.split()):
                    raise Failure("ls missing system directories")
                records.append(dict(command=line, cli_start=cli_start, ready=ready, cli_exit=rc, out=event))
            if sum(e["parts"][:2] == ["RSH", "OUT"] for e in op.events) != 2:
                raise Failure("expected two OUT records")
            evidence = json.dumps(dict(metadata, cpu=cpu, boot=boot_id, commands=records))
            (directory / "result.json").write_text(evidence)
            print(evidence, flush=True)  # The runner retains the normal log on success.


def main(config, phase):
    if phase == "build":
        ppc_build(config)
        BASELINE.write_text(digest(SOURCE))
        return
    if digest(SOURCE) != BASELINE.read_text():
        # Mutations run in verify. Rebuild their ISO from the modified guest source.
        # Track shell.bin and its consumers in the same make dependency graph.
        make(*PPC_MAKE, f"IMAGE={config}", f"PPC_USER_OUT={ppc_output(config)}/user",
             "all", "private-iso")
    iso = ppc_output(config) / "boot.iso"
    sha = os.environ.get("GITHUB_SHA") or subprocess.check_output(
        ["git", "rev-parse", "HEAD"], cwd=os.environ["OS32_CHECK_REPOSITORY"], text=True).strip()
    metadata = dict(sha=sha, iso_sha256=digest(iso))
    for cpu, prefix in (("7450", b"8000"), ("7400", b"000c")):
        boot(cpu, prefix, iso, metadata)


if __name__ == "__main__":
    try:
        main(*sys.argv[1:])
    except Failure as exc:
        print(exc)
        sys.exit(1)
    except (OSError, subprocess.CalledProcessError) as exc:
        print(exc)
        sys.exit(2)
