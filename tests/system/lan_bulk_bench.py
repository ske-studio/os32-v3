"""期待の出所: LAN_BULK_DESIGN の追記 2026-12-19 §7 M0・N4。"""
import csv
import io
from pathlib import Path
from unittest.mock import patch
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.lan_bulk_bench import FIELDS, PROBE, drive_stimuli, latency, rows, write_group

from tools import lan_bulk_bench as bench
from tools.host_rshell import Operator

FIX = Path("tests/support/fixtures/lan_bulk_bench")


def verify(config):
    class Clock:
        now = 0

        def monotonic_ns(self):
            return self.now

        def sleep(self, seconds):
            self.now += round(seconds * 10**9)

    clock = Clock()
    times = []
    def stimulate():
        times.append(clock.now)
        clock.now += 126_000_000
        return len(times) == 2

    planned = drive_stimuli(1, stimulate, clock)
    if times != [0, 126_000_000] or planned - len(times) != 4:
        raise Failure("unsent periods omitted")
    sent = {i: i*50_000_000 for i in range(1, 21)}
    received = {i: sent[i] + (i+31)*1_000_000 for i in reversed(sent)}
    received[20] = sent[20] + 100_000_000
    summary = latency(sent, received)
    if (summary["median_ms"], summary["p95_ms"], summary["max_ms"], summary["latency_verdict"]) != (41.5, 50, 100, "pass"):
        raise Failure("stimulus distribution mismatch")
    received[20] += 1
    if latency(sent, received)["latency_verdict"] != "fail":
        raise Failure("maximum latency ignored")
    del received[1]
    summary = latency(sent, received)
    if (summary["stim_missing"], summary["latency_verdict"]) != (1, "indeterminate"):
        raise Failure("missing stimulus accepted")

    class Transport:
        generation = 7
        def notify_number(self, svc, kind, data):
            self.wire = data

    transport = Transport()
    op = Operator(transport)
    op.session_start(10)
    boot = "a"*32
    for mode in ("cui", "gui"):
        op.accept_ready(7, 10, boot, mode, "none", "idle")
        ident, _ = op.stimulate(mode)
        i = ident.encode()
        if mode == "cui":
            wire = i + b" lanstim echo\n"
            body = b"> lanstim echo\n" + i + b" active\n\x04"
        else:
            wire = b"\x01" + i + b" lanstim present\n"
            body = b"gs:" + i + b" presented active\r\ngs:" + i + b" end 0\r\n"
        if transport.wire != wire:
            raise Failure("stimulus framing mismatch")
        body = b"\r\n" + body
        for bad in (body.replace(i, b"deadbeef"), body[:-3]):
            op.accept_output(7, 10, boot, ident, 0, bad, len(bad), mode)
            if op.stimulus_results(False):
                raise Failure("unconfirmed stimulus accepted")
        op.accept_output(7, 10, boot, ident, 0, body, len(body), mode)
        records = op.stimulus_results(True)
        if len(records) != 1 or records[0]["id"] != ident or records[0]["received"] is None:
            raise Failure("stimulus confirmation missing")
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "trial.csv"
        command = ["lanbench", "baseline", "--repeat", "1", "--seconds", "10"]
        output = ("sfs start\n> sfs run " + " ".join(command) + "\n"
                  "trial=1 op=3 offset=0 cold=0 elapsed_us=123 empty_us=0 bytes=0 crc32=0 result=0\r\n"
                  "exit 0\nsfs stats\n")
        for machine, options, expected in [
            ("powermac", ["--host-lanbench"], ["rshell.py", "--transport", "lan", "--timeout", "42",
                                               "cmd", "/host/lanbench.bin", *command[1:]]),
            ("pc98", ["--port", "COM1"], ["rshell_serial.py", "--port", "COM1", "--sfs-lan",
                                   "--timeout", "42", "cmd", "sfs run " + " ".join(command)]),
            ("pc98", ["--endpoint", "test"], ["rshell.py", "--transport", "lan", "--timeout", "42",
                                      "--endpoint", "test", "cmd", *command]),
        ]:
            with patch.object(subprocess, "run", return_value=subprocess.CompletedProcess([], 0, output)) as run:
                rc = bench.main(["--mode", "baseline", "--machine", machine, "--nic", "nic",
                                 "--sha", "abc", "--repeat", "1", "--timeout", "42", "--csv", str(path), *options])
            argv = run.call_args.args[0]
            if [Path(argv[1]).name, *argv[2:]] != expected:
                raise Failure("benchmark command mismatch")
            records = list(csv.DictReader(path.read_text().splitlines()))
            if (rc or [r["kind"] for r in records] != ["trial", "median", "p95", "max", "min"]
                    or records[1]["elapsed_us"] != "123"
                    or any(r[k] for r in records for k in ("tick_hz", "probe_elapsed_us", *PROBE[1:]))):
                raise Failure("non-debug CSV mismatch")
            for result, expected_result in ((3, "3"), (0, "-1")):
                failed = output.replace("result=0", f"result={result}") + "READ=1 elapsed_us="
                with patch.object(subprocess, "run", return_value=subprocess.CompletedProcess([], 1, failed)):
                    rc = bench.main(["--mode", "baseline", "--machine", machine, "--nic", "nic",
                                     "--sha", "abc", "--repeat", "1", "--timeout", "42", "--csv", str(path), *options])
                records = list(csv.DictReader(path.read_text().splitlines()))
                if (rc != 1 or len(records) != 1 or records[0]["kind"] != "trial"
                        or records[0]["result"] != expected_result or records[0]["probe_elapsed_us"]):
                    raise Failure("failed command result mismatch")
        for verdict in ("pass", "fail", "indeterminate"):
            sample = dict(result=0, elapsed_us=1, payload_Bps=0, bytes=0, latency_verdict=verdict)
            with patch.object(bench, "foreground_trial", return_value=sample):
                rc = bench.main(["--mode", "baseline", "--stim", "rshell", "--machine", "pc98",
                                 "--nic", "nic", "--sha", "abc", "--repeat", "1",
                                 "--csv", str(Path(tmp) / "trial.csv")])
            if rc != int(verdict != "pass"):
                raise Failure("stimulus verdict exit code mismatch")
        exe = Path(tmp) / "guest"
        subprocess.run(["cc", "-O2", "-I.", "-I" + str(FIX), "-x", "c",
                        FIX / "guest.inc", "-o", exe], check=True)
        guest = subprocess.run([exe], text=True, capture_output=True)
    if guest.returncode:
        raise Failure("guest CRC or result code mismatch")
    micro = [dict(pair.split("=") for pair in line.split()) for line in guest.stdout.splitlines() if line.startswith("trial=") and (" op=0 " in line or " op=1 " in line)]
    if len(micro) != 16:
        raise Failure("missing micro trial")
    for index, row in enumerate(micro):
        n = int(row["bytes"])
        pattern = bytes(range(256)) * (n//256)
        if (int(row["crc32"]) != zlib.crc32(pattern) or row["result"] != "0"
                or row["empty_us"] != "100" or int(row["elapsed_us"]) != (250 if index % 2 else 0)):
            raise Failure("micro timing or contents mismatch")
    printed = "\n".join(line for line in guest.stdout.splitlines() if " op=4 " in line)
    sample = rows(printed, 1, "read", 256)[0]
    if (sample["result"] or sample["check_us"] != 100
            or sample["elapsed_us"] != sample["check_us"] + sample["transfer_us"]
            or f" Bps={sample['payload_Bps']}" not in printed):
        raise Failure("guest line mismatch")
    text = (FIX / "read.txt").read_text()
    read_line = "READ=1 " + " ".join(f"{name}={i}" for i, name in enumerate(PROBE, 21))
    text = "tick_hz=100000000\n" + text.replace("\n", "\n" + read_line + "\n", 1)
    trials = rows(text, 4, "read", 100)
    if (trials[0]["tick_hz"] != 100000000 or trials[0]["probe_elapsed_us"] != 21 or
            trials[0]["fg_us"] != 33 or "fg_us" in trials[1]):
        raise Failure("READ sample mapping mismatch")
    output = io.StringIO()
    writer = csv.DictWriter(output, FIELDS)
    writer.writeheader()
    meta = dict(machine="powermac", nic="gem", sha="abc", direction="read", dest="", N="", C="")
    write_group(writer, meta, trials)
    records = list(csv.DictReader(io.StringIO(output.getvalue())))
    if [r["elapsed_us"] for r in records] != ["20", "50", "10", "30", "25.0", "50", "50", ""]:
        raise Failure("percentile mismatch")
    if [r["payload_Bps"] for r in records[:3]] != ["5000000", "2000000", "12500000"]:
        raise Failure("throughput mismatch")
    if [r["transfer_us"] for r in records[:3]] != ["", "", "8"]:
        raise Failure("transfer time mismatch")
    if any(r["transfer_us"] for r in records[4:]):
        raise Failure("mixed timing summarized")
    timed = io.StringIO()
    timed_writer = csv.DictWriter(timed, FIELDS)
    write_group(timed_writer, meta, [trials[2], dict(trials[2], check_us=3, transfer_us=7, payload_Bps=14285714)])
    if [r["transfer_us"] for r in csv.DictReader(io.StringIO(timed.getvalue()), FIELDS)] != ["8", "7", "7.5", "8", "8", "8"]:
        raise Failure("transfer summary mismatch")
    if records[-1]["kind"] != "min" or records[-1]["payload_Bps"] != "2000000":
        raise Failure("minimum throughput mismatch")
    # With twenty observations the 95th percentile is the second largest.
    twenty = [dict(trials[0], elapsed_us=i) for i in range(20, 0, -1)]
    separate = io.StringIO()
    twenty_writer = csv.DictWriter(separate, FIELDS)
    twenty_writer.writeheader()
    write_group(twenty_writer, meta, twenty)
    summary = list(csv.DictReader(io.StringIO(separate.getvalue())))[-4:-1]
    if [r["elapsed_us"] for r in summary] != ["10.5", "19", "20"]:
        raise Failure("percentile mismatch")
    if rows(text, 5, "read", 100)[-1]["result"] != -1:
        raise Failure("missing trial accepted")
    bad = rows(text.replace("result=0", "result=-7", 1), 4, "read", 100)
    if bad[0]["result"] != -7 or write_group(writer, meta, bad):
        raise Failure("failed trial accepted")


if __name__ == "__main__":
    main(lambda config: None, verify)
