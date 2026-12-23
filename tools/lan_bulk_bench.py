"""Measure LAN throughput and optional 20 Hz foreground input or display latency."""
import argparse
import base64
import time
import csv
from pathlib import Path
import re
from statistics import median
import subprocess
import sys
import zlib

PROBE = ("elapsed_us", "frames", "dispatch_cycles", "handoff_cycles", "copy_nic_cycles",
         "copy_link_cycles", "copy_save_cycles", "rx_irq", "tx_irq", "max_no_yield_us",
         "idle_us", "irq_us", "fg_us")
FIELDS = ("kind", "machine", "nic", "sha", "direction", "dest", "N", "C", "trial",
          "bytes", "elapsed_us", "check_us", "transfer_us", "payload_Bps", "crc32", "result", "tick_hz", "probe_elapsed_us", *PROBE[1:],
          "stim", "stim_count", "stim_missing", "median_ms", "p95_ms", "max_ms", "latency_verdict")
OPS = {"baseline": 3, "read": 4, "write": 5}
LINE = re.compile(r"trial=(\d+) op=(\d+) offset=0 cold=0 elapsed_us=(\d+) "
                  r"empty_us=0 bytes=(\d+) crc32=(\d+) result=(-?\d+)"
                  r"(?: check_us=(\d+) transfer_us=(\d+) Bps=\d+)?")


def rows(output, count, direction, size, returncode=0):
    samples = {}
    hz = ""
    trial = None
    for line in output.splitlines():
        line = line.strip()
        if line.startswith("tick_hz="):
            value = line[8:]
            hz = int(value) if value.isdecimal() else ""
        if not returncode and trial is not None and line.startswith("READ=1 "):
            fields = dict(pair.split("=") for pair in line.split()[1:])
            for name in PROBE:
                samples[trial]["probe_elapsed_us" if name == "elapsed_us" else name] = int(fields[name])
            trial = None
            continue
        match = LINE.fullmatch(line.strip())
        if not match:
            continue
        trial, op, elapsed, actual, crc, result = map(int, match.groups()[:6])
        # Older images and --stim omit these: their speed includes the CRC.
        check, transfer = (int(v) if v else "" for v in match.groups()[6:])
        timed = transfer or elapsed
        if trial in samples or not 1 <= trial <= count or op != OPS[direction]:
            raise ValueError("unexpected trial")
        expected = 0 if direction == "baseline" else size
        if returncode and not result:
            result = -1
        if not result and (not elapsed or actual != expected):
            result = -2
        samples[trial] = dict(trial=trial, tick_hz=hz, bytes=actual, elapsed_us=elapsed,
                              check_us=check, transfer_us=transfer,
                              payload_Bps=actual*1000000//timed if timed else "",
                              crc32=crc, result=result)
    return [samples.get(i, dict(trial=i, result=-1)) for i in range(1, count+1)]


def write_group(writer, meta, trials):
    for trial in trials:
        writer.writerow(dict(meta, kind="trial", **trial))
    if any(t["result"] for t in trials):
        return False
    rank = (95 * len(trials) + 99) // 100 - 1
    timed = ("check_us", "transfer_us") if all(t.get("transfer_us") for t in trials) else ()
    for kind, statistic in (("median", median), ("p95", lambda a: sorted(a)[rank]), ("max", max)):
        writer.writerow(dict(meta, kind=kind, result=0, **{
            name: statistic([t[name] for t in trials])
            for name in ("elapsed_us", *timed, "payload_Bps", "bytes")}))
    slowest = min(trials, key=lambda t: t["payload_Bps"])
    writer.writerow(dict(meta, kind="min", result=0, **{
        name: slowest[name] for name in (*timed, "payload_Bps")}))
    return True


def latency(sent, received, missed_slots=0):
    delays = sorted((received[k] - t) / 1_000_000 for k, t in sent.items() if k in received)
    count = len(sent) + missed_slots
    missing = count - len(delays)
    result = dict(stim_count=count, stim_missing=missing, latency_verdict="indeterminate")
    if delays:
        p95 = delays[(95 * len(delays) - 1) // 100]
        result.update(median_ms=median(delays), p95_ms=p95, max_ms=delays[-1])
        if not missing:
            result["latency_verdict"] = "pass" if p95 <= 50 and delays[-1] <= 100 else "fail"
    return result


def drive_stimuli(seconds, stimulate, clock=time):
    period = 50_000_000
    start = clock.monotonic_ns()
    stop = start + seconds * 10**9
    due = start
    while due < stop:
        clock.sleep(max(0, due - clock.monotonic_ns()) / 10**9)
        now = clock.monotonic_ns()
        if now >= stop:
            break
        due = start + ((now - start) // period + 1) * period
        if stimulate():
            stop = min(stop, clock.monotonic_ns())
            break
    return max(1, (stop - start + period - 1) // period)


def foreground_trial(a, direction, dest):
    from remote_transport import CommandTransport
    transport = CommandTransport(endpoint=a.endpoint)
    mode = "cui" if a.stim == "rshell" else "gui"
    sent, received = {}, {}
    planned = 0

    def command(line):
        result = transport.request(mode, line, a.timeout)
        if not result.get("complete"):
            raise ValueError(f"{line}: {result.get('error', result.get('state'))}")
        body = base64.b64decode(result["body_b64"]).removesuffix(b"\x04").decode("ascii")
        return re.sub(r"^gs:[0-9a-f]{8} ", "", body, flags=re.MULTILINE)

    def collect(finish):
        result = transport.call("stim_results", a.timeout, finish=finish)
        finished = False
        for row in result["records"]:
            if row["id"] in sent and row["received"] is not None:
                received[row["id"]] = row["received"]
                finished |= row["finished"]
        return finished

    sample = dict(trial=1, result=-1)
    try:
        collect(True)
        count = a.seconds if direction == "baseline" else a.bytes
        args = f"lanstim begin {direction} {count}"
        if direction == "read" and dest:
            args += " " + dest
        if "started" not in command(args).splitlines():
            raise ValueError("foreground trial did not start")
        def stimulate():
            event = transport.call("stim", a.timeout, mode=mode)
            if event.get("ok"):
                sent[event["id"]] = event["sent"]
            return collect(False) and direction != "baseline"

        planned = drive_stimuli(a.seconds if direction == "baseline" else a.timeout, stimulate)
        deadline = time.monotonic() + a.timeout
        while time.monotonic() < deadline:
            collect(False)
            if len(received) == len(sent):
                break
            time.sleep(0.01)
        collect(True)
        while True:
            output = command("lanstim result")
            if "pending" not in output.splitlines() or time.monotonic() >= deadline:
                probe = dict(re.findall(r"^probe(\d+)=(\d+)\s*$", output, re.MULTILINE))
                if len(probe) == len(PROBE):
                    output += "\nREAD=1 " + " ".join(f"{name}={probe[str(i)]}" for i, name in enumerate(PROBE))
                # The foreground prints clock metadata after its trial line.
                hz = re.search(r"^tick_hz=(\d+)", output, re.MULTILINE)
                if hz:
                    output = hz[0] + "\n" + output
                sample = rows(output, 1, direction, a.bytes)[0]
                break
            time.sleep(0.05)
    except (OSError, ValueError, KeyError) as exc:
        print(f"{a.stim} {direction}: {exc}", file=sys.stderr)
    finally:
        transport.close()
    sample.update(latency(sent, received, max(0, planned - len(sent))), stim=a.stim)
    if sample["result"]:
        sample["latency_verdict"] = "indeterminate"
    return sample


def bench_command(a, args):
    if a.port:
        return [sys.executable, str(Path(__file__).with_name("rshell_serial.py")),
                "--port", a.port, "--sfs-lan", "--timeout", str(a.timeout),
                "cmd", "sfs run " + " ".join(args)]
    cmd = [sys.executable, str(Path(__file__).with_name("rshell.py")),
           "--transport", "lan", "--timeout", str(a.timeout)]
    if a.endpoint:
        cmd += ["--endpoint", a.endpoint]
    return cmd + ["cmd", *args]


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--mode", required=True, choices=("baseline", "legacy", "bulk"))
    route = p.add_mutually_exclusive_group()
    route.add_argument("--stim", choices=("rshell", "gshell"), help="測定像専用の LAN 刺激")
    route.add_argument("--host-lanbench", action="store_true", help="run /host/lanbench.bin on a RAM-root CD")
    route.add_argument("--port", help="serial port for sfs run over LAN (default: LAN rshell with mounted /host)")
    p.add_argument("--csv", required=True, type=Path)
    p.add_argument("--machine")
    p.add_argument("--nic")
    p.add_argument("--sha", help="tested guest build SHA")
    p.add_argument("--host-root", type=Path, help="directory exported as /host")
    p.add_argument("--dest", help="save read data to this guest path")
    p.add_argument("--repeat", type=int, default=5)
    p.add_argument("--bytes", type=int, default=4194304)
    p.add_argument("--seconds", type=int, default=10)
    p.add_argument("--timeout", type=int, default=300)
    p.add_argument("--endpoint")
    a = p.parse_args(argv)
    if a.mode == "bulk":
        p.error("bulk は未実装")
    if not all((a.machine, a.nic, a.sha)):
        p.error("--machine, --nic and --sha are required")
    if min(a.repeat, a.bytes, a.seconds, a.timeout) < 1:
        p.error("counts and timeout must be positive")
    if a.mode == "legacy":
        if not a.host_root:
            p.error("legacy requires --host-root")
        block = bytes(range(256))*128
        with (a.host_root / "lanbench.dat").open("wb") as f:
            for pos in range(0, a.bytes, len(block)):
                f.write(block[:a.bytes-pos])
    success = True
    with a.csv.open("w", newline="") as f:
        writer = csv.DictWriter(f, FIELDS)
        writer.writeheader()
        for direction in (("baseline",) if a.mode == "baseline" else ("read", "write")):
            trials = []
            dest = ""
            for trial in range(1, a.repeat + 1):
                args = ["/host/lanbench.bin" if a.host_lanbench else "lanbench", direction, "--repeat", "1"]
                if direction == "baseline":
                    args += ["--seconds", str(a.seconds)]
                else:
                    args += ["--bytes", str(a.bytes)]
                    if direction == "write":
                        dest = "/host/lanwrite.dat"
                        args += ["--path", dest]
                        output = a.host_root / "lanwrite.dat"
                        output.unlink(missing_ok=True)
                    elif a.dest:
                        dest = a.dest
                        args += ["--dest", dest]
                if a.stim:
                    sample = foreground_trial(a, direction, dest)
                else:
                    run = subprocess.run(bench_command(a, args), stdout=subprocess.PIPE, text=True)
                    sample = rows(run.stdout, 1, direction, a.bytes, run.returncode)[0]
                if direction == "write" and not sample["result"]:
                    length = crc = 0
                    try:
                        with output.open("rb") as stream:
                            while chunk := stream.read(32768):
                                length += len(chunk)
                                crc = zlib.crc32(chunk, crc)
                    except OSError:
                        sample["result"] = -3
                    if length != a.bytes or crc != sample["crc32"]:
                        sample["result"] = -3
                if a.stim:
                    if sample["result"]:
                        sample["latency_verdict"] = "indeterminate"
                    success &= sample["latency_verdict"] == "pass"
                trials.append(dict(sample, trial=trial))
            meta = dict(machine=a.machine, nic=a.nic, sha=a.sha, direction=direction,
                        dest=dest, N="", C="")
            success &= write_group(writer, meta, trials)
    return int(not success)


if __name__ == "__main__":
    sys.exit(main())
