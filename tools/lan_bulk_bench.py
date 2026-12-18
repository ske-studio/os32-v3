"""Run M0a guest measurements through the existing LAN rshell."""
import argparse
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
          "bytes", "elapsed_us", "payload_Bps", "crc32", "result", "tick_hz", "probe_elapsed_us", *PROBE[1:])
OPS = {"baseline": 3, "read": 4, "write": 5}
LINE = re.compile(r"trial=(\d+) op=(\d+) offset=0 cold=0 elapsed_us=(\d+) "
                  r"empty_us=0 bytes=(\d+) crc32=(\d+) result=(-?\d+)")


def rows(output, count, direction, size):
    samples = {}
    hz = ""
    trial = None
    for line in output.splitlines():
        line = line.strip()
        if line.startswith("tick_hz="):
            value = line[8:]
            hz = int(value) if value.isdecimal() else ""
        if trial is not None and line.startswith("READ=1 "):
            fields = dict(pair.split("=") for pair in line.split()[1:])
            for name in PROBE:
                samples[trial]["probe_elapsed_us" if name == "elapsed_us" else name] = int(fields[name])
            trial = None
            continue
        match = LINE.fullmatch(line.strip())
        if not match:
            continue
        trial, op, elapsed, actual, crc, result = map(int, match.groups())
        if trial in samples or not 1 <= trial <= count or op != OPS[direction]:
            raise ValueError("unexpected trial")
        expected = 0 if direction == "baseline" else size
        if not result and (not elapsed or actual != expected):
            result = -2
        samples[trial] = dict(trial=trial, tick_hz=hz, bytes=actual, elapsed_us=elapsed,
                              payload_Bps=actual*1000000//elapsed if elapsed else "",
                              crc32=crc, result=result)
    return [samples.get(i, dict(trial=i, result=-1)) for i in range(1, count+1)]


def write_group(writer, meta, trials):
    for trial in trials:
        writer.writerow(dict(meta, kind="trial", **trial))
    if any(t["result"] for t in trials):
        return False
    rank = (95 * len(trials) + 99) // 100 - 1
    for kind, statistic in (("median", median), ("p95", lambda a: sorted(a)[rank]), ("max", max)):
        writer.writerow(dict(meta, kind=kind, result=0, **{
            name: statistic([t[name] for t in trials])
            for name in ("elapsed_us", "payload_Bps", "bytes")}))
    writer.writerow(dict(meta, kind="min", result=0, payload_Bps=min(t["payload_Bps"] for t in trials)))
    return True


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--mode", required=True, choices=("baseline", "legacy", "bulk"))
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
        with (a.host_root / "lanbench.bin").open("wb") as f:
            for pos in range(0, a.bytes, len(block)):
                f.write(block[:a.bytes-pos])
    success = True
    with a.csv.open("w", newline="") as f:
        writer = csv.DictWriter(f, FIELDS)
        writer.writeheader()
        for direction in (("baseline",) if a.mode == "baseline" else ("read", "write")):
            cmd = [sys.executable, str(Path(__file__).with_name("rshell.py")),
                   "--transport", "lan", "--timeout", str(a.timeout)]
            if a.endpoint:
                cmd += ["--endpoint", a.endpoint]
            trials = []
            dest = ""
            for trial in range(1, a.repeat + 1):
                args = ["cmd", "lanbench", direction, "--repeat", "1"]
                if direction == "baseline":
                    args += ["--seconds", str(a.seconds)]
                else:
                    args += ["--bytes", str(a.bytes)]
                    if direction == "write":
                        dest = "/host/lanwrite.bin"
                        args += ["--path", dest]
                        output = a.host_root / "lanwrite.bin"
                        output.unlink(missing_ok=True)
                    elif a.dest:
                        dest = a.dest
                        args += ["--dest", dest]
                run = subprocess.run(cmd + args, stdout=subprocess.PIPE, text=True)
                sample = rows(run.stdout if not run.returncode else "", 1, direction, a.bytes)[0]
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
                trials.append(dict(sample, trial=trial))
            meta = dict(machine=a.machine, nic=a.nic, sha=a.sha, direction=direction,
                        dest=dest, N="", C="")
            success &= write_group(writer, meta, trials)
    return int(not success)


if __name__ == "__main__":
    sys.exit(main())
