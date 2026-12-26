"""Plan, run and collect registry checks in local or hosted builds."""
import argparse
from collections import Counter, defaultdict, deque
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
import importlib.util
import io
import json
import math
import os
from pathlib import Path
import queue
import re
import shutil
import socket
import subprocess
import sys
import sysconfig
import tempfile
from threading import Lock
import time

from tests.support.tracked import paths
from tests.support.registry import BUNDLE_SECONDS, config_component, exemption, legacy_codes, load
from tests.support.registry_lint import host_modules, machine_includes, mutation_targets
from tests.support.impact import comparison, impact, pc98_consumers, weekly_configurations
from tools.ownership import Inventory, OwnershipError, git

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from build_compare import copy_candidate
import fetch_fonts


def prerequisites(environment, cpu, config, sources):
    missing = set()
    if environment == "python-yaml" and importlib.util.find_spec("yaml") is None:
        missing.add("missing Python module yaml")
    if environment in ("python", "python-yaml"):
        return missing
    qemu = environment.startswith("qemu-ppc")
    ppc = qemu or environment == "linux-ppc-cross" or environment == "linux-cross" and cpu == "ppc"
    directory = Path(os.environ.get("PPC_CROSS_DIR" if ppc else "CROSS_DIR",
                                    Path.home() / "opt" / ("cross-ppc" if ppc else "cross")))
    prefix = "powerpc-elf" if ppc else "i386-elf"
    tools = ["make", "python3"]
    if qemu:
        tools.append("qemu-system-ppc")
    modules = []
    public = "make:iso" in sources
    if not ppc or public:
        tools += ["gcc", "cargo", "rustc", "xorriso", "nasm"]
        modules = ["lz4", "yaml", "PIL", "fontTools"]
    files = []
    if public or ppc and "make:private-iso" in sources:
        tools += ["genisoimage", "isoinfo"]
        files.append(Path(os.environ.get("LIBFAKETIME", Path("/usr/lib") /
                          sysconfig.get_config_var("MULTIARCH") / "faketime/libfaketime.so.1")))
        modules.append("lz4")
        if config in ("sh", "link-sh", "powermac"):
            modules.extend(["PIL", "fontTools"])
    for module in set(modules):
        if importlib.util.find_spec(module) is None:
            missing.add(f"missing Python module {module}")
    chains = [(directory, prefix)]
    if public:
        tools.extend(["hmount", "hls", "hcopy", "humount"])
        other = ("CROSS_DIR", "cross", "i386-elf") if ppc else ("PPC_CROSS_DIR", "cross-ppc", "powerpc-elf")
        chains.append((Path(os.environ.get(other[0], Path.home() / "opt" / other[1])), other[2]))
    for directory, prefix in chains:
        tools.extend(directory / "bin" / f"{prefix}-{tool}" for tool in
                     ("gcc", "as", "ar", "ld", "objcopy", "objdump", "nm", "readelf"))
        files.extend(directory / prefix / name for name in ("include/stdio.h", "lib/libc.a"))
    for tool in tools:
        if not shutil.which(tool):
            missing.add(f"missing tool {tool}")
    if qemu:
        files.append(Path("/usr/share/qemu/openbios-ppc"))
    for path in files:
        try:
            with path.open("rb") as stream:
                if not stream.read(1):
                    missing.add(f"empty prerequisite {path}")
        except OSError:
            missing.add(f"unreadable prerequisite {path}")
    if environment == "qemu-ppc-net":
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
                sock.bind(("127.0.0.1", 0))
        except OSError:
            missing.add("loopback UDP bind (AF_INET)")
    return missing


class MissingPrerequisites(OSError):
    pass


def clear_row_evidence(output, name, config):
    destination = output
    for component in ("evidence", name, config):
        if not config_component(component):
            raise ValueError(f"invalid evidence component {component!r}")
        destination = destination / component
        if destination.is_symlink():
            raise ValueError(f"invalid evidence directory {destination}")
    if destination.exists():
        shutil.rmtree(destination)
    return destination


def clear_selected_evidence(plan, args):
    """Drop evidence of the selected rows before anything can stop the run (no stale proof)."""
    for row, _cpu, config in plan:
        clear_row_evidence(args.output, row["id"], config)


def check_prerequisites(plan, args, identity):
    failures = {}
    for row, bundle, config in plan:
        if not exemption(row, config, args.gate):
            missing = prerequisites(row["environment"], bundle.partition("-")[0], config, row["sources"])
            if missing:
                failures[row["id"], config] = missing
    if failures:
        records = []
        for row, cpu, config in plan:
            name = row["id"]
            exempt = exemption(row, config, args.gate)
            if exempt:
                status, reason = exempt
            elif (name, config) in failures:
                status, reason = "ERROR", ", ".join(sorted(failures[name, config]))
            else:
                continue
            log = f"{name}-{config}.log"
            (args.output / log).write_text(reason + "\n")
            records.append(dict(id=name, config=config, status=status, reason=reason,
                                seconds=0, mutation_wall=0, log=log, mutations={}))
        bundle = args.output / f"bundle-{args.bundle or 'all'}.json"
        bundle.write_text(json.dumps(dict(identity=identity, records=records, seconds=0)))
        missing = set.union(*failures.values())
        raise MissingPrerequisites("\n".join(sorted(missing)))


def mutate(tree, mutation):
    op = next(k for k in ("remove", "append", "replace") if k in mutation)
    path = tree / mutation[op]
    if not path.is_file() or not path.resolve().is_relative_to(tree):
        raise ValueError(f"invalid target {path}")
    if op == "remove":
        path.unlink()
    elif op == "append":
        with path.open("ab") as file:
            file.write(b"\x01")
    else:
        source = path.read_text()
        if source.count(mutation["old"]) != 1:
            raise ValueError("mutation target not unique")
        path.write_text(source.replace(mutation["old"], mutation["new"]))


def snapshot(destination):
    copy_candidate(ROOT, destination)
    (destination / ".check-index.json").write_text(json.dumps(sorted(paths(ROOT))))
    fonts = fetch_fonts.MEMBERS | fetch_fonts.INCONSOLATA_MEMBERS | fetch_fonts.JFDOT_MEMBERS
    names = [name for name, _ in fonts.values()]
    names.extend((fetch_fonts.OFL_NAME, fetch_fonts.JFDOT_LICENSE_NAME))
    for name in names:
        path = Path("assets/fonts") / name
        if (ROOT / path).is_file():
            shutil.copy2(ROOT / path, destination / path)


STATES = ("PASS", "FAIL", "ERROR", "NOT_RUN", "NOT_APPLICABLE", "DEFERRED", "REUSED")


PPC_PACK_SECONDS = 720


def ppc_bundles(rows):
    groups = defaultdict(list)
    for row in rows:
        for config in row["arch"].get("ppc", []):
            group = "build"
            if row["environment"] == "qemu-ppc-net":
                group = "net"
            elif row["environment"] == "qemu-ppc" and row["level"] == "L4":
                group = "guest"
            seconds = row.get("ppc_seconds", {}).get(config)
            groups[group].append((seconds, (row["id"], config)))

    return pack_groups(groups, "ppc", PPC_PACK_SECONDS)


def x86_bundles(rows):
    groups = defaultdict(list)
    for row in rows:
        for config in row["arch"].get("x86", []):
            group = "weekly" if config in row.get("weekly_only", ()) else "checks"
            seconds = row.get("x86_seconds", {}).get(config)
            groups[group].append((seconds, (row["id"], config)))
    return pack_groups(groups, "x86", 300)


def pack_groups(groups, cpu, target):
    bundles = {}
    for group, entries in groups.items():
        packed = []
        singles = []
        for seconds, key in entries:
            if seconds is None or seconds > target:
                singles.append(key)
            else:
                packed.append((seconds, key))
        total = sum(seconds for seconds, _ in packed)
        loads = [0] * ((total + target - 1) // target)
        for seconds, key in sorted(packed, key=lambda item: (-item[0], item[1])):
            index = min(range(len(loads)), key=loads.__getitem__)
            if loads[index] + seconds > target:
                index = len(loads)
                loads.append(0)
            loads[index] += seconds
            bundles[key] = f"{cpu}-{group}-{index + 1}"
        for number, key in enumerate(sorted(singles), len(loads) + 1):
            bundles[key] = f"{cpu}-{group}-{number}"
    return bundles


def split_x86(entries, consumers):
    x86 = [e for e in entries if e["bundle"].startswith("x86-")]
    names = sorted({e["bundle"] for e in x86})
    late = {e["bundle"] for e in x86 if (e["id"], e["config"]) in consumers}
    return [b for b in names if b not in late], [b for b in names if b in late]


def selection(rows, args):
    rows = [row for row in rows if row["gates"] or row["id"] in (args.check or ())]
    bundles = ppc_bundles(rows)
    bundles.update(x86_bundles(rows))
    for row in rows:
        for cpu, configs in row["arch"].items():
            for config in configs:
                bundle = bundles[row["id"], config] if cpu != "host" else cpu
                if ((not args.check or row["id"] in args.check)
                        and (not args.config or args.config == config)
                        and (not args.bundle or args.bundle in (cpu, bundle))):
                    yield row, (cpu if args.bundle == cpu else bundle), config


def worktree_changes(root):
    base = git(root, "merge-base", "origin/main", "HEAD").decode().strip()
    tracked = git(root, "diff", "--no-renames", "--name-only", "-z", base, "--")
    added = git(root, "ls-files", "--others", "--exclude-standard", "-z")
    return os.fsdecode(tracked + added).split("\0")[:-1]


def local_plan(rows, plan, args):
    if (args.command != "run" or not args.check or args.config or args.all_configs
            or args.full or args.gate == "weekly" or args.base or args.plan_file):
        return plan
    if all(bundle == "host" for _, bundle, _ in plan):
        return plan
    try:
        selected = impact(rows, worktree_changes(ROOT), Inventory(ROOT))
    except (OSError, subprocess.CalledProcessError, ValueError) as exc:
        print(f"Using all configurations: {exc}")
        return plan
    keys = {tuple(entry) for entry in selected["entries"]}
    cpus = {"host"}
    for row in rows:
        for cpu, configs in row["arch"].items():
            if any((row["id"], config) in keys for config in configs):
                cpus.add(cpu)
    reason = ", ".join(sorted(set(selected["paths"].values())))
    result = []
    for row, bundle, config in plan:
        if not row["gates"]:
            result.append((row, bundle, config))
            continue
        if bundle.partition("-")[0] in cpus:
            result.append((row, bundle, config))
        else:
            print(f"{row['id']}/{config}: NOT_SELECTED ({reason})")
    return result


def manifest(plan, identity):
    try:
        inventory = Inventory(ROOT)
    except OwnershipError:
        inventory = None
    ownership = {}
    for path in inventory.paths if inventory is not None else ():
        try:
            ownership[path] = inventory.lookup(path)["kind"]
        except OwnershipError:
            ownership[path] = None  # src_owner reports invalid placement on the full run.
    entries = []
    for row, bundle, config in plan:
        cpu = bundle.partition("-")[0]
        inputs = {path: ownership.get(path) for path in row["sources"]}
        if any(path.startswith("make:") for path in inputs):
            for target in (ROOT / "build/targets").glob(f"{cpu}-*.mk"):
                path = target.relative_to(ROOT).as_posix()
                inputs[path] = ownership.get(path)

        mids = [m["id"] for m in row["mutations"] if m["config"] == config
                and identity["mutate"] and not exemption(row, config, identity["gate"])]
        entries.append(dict(id=row["id"], config=config, bundle=bundle, owner=row["subsystem"],
                            level=row["level"], environment=row["environment"], inputs=inputs,
                            mutations=mids))
    return dict(identity=identity, entries=entries)


def state(rc):
    return {0: "PASS", 1: "FAIL"}.get(rc, "ERROR")


def save_evidence(tree, destination):
    evidence = tree / "evidence"
    if not evidence.is_dir() or evidence.is_symlink():
        return
    for case in sorted(evidence.glob("*/*")):
        if not case.is_dir() or case.resolve() != case:
            continue
        remaining = 4 * 1024 * 1024
        truncated = {}
        directory = destination / case.relative_to(evidence)
        directory.mkdir(parents=True, exist_ok=True)
        for path in sorted(case.rglob("*")):
            if not path.is_file() or path.resolve() != path:
                continue
            relative = path.relative_to(case)
            target = directory / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            limit = remaining if path.suffix.lower() in (".ppm", ".png") else min(remaining, 256 * 1024)
            with path.open("rb") as stream:
                data = stream.read(limit)
            target.write_bytes(data)
            remaining -= len(data)
            truncated[str(relative)] = path.stat().st_size - len(data)
        (directory / "manifest.json").write_text(json.dumps(dict(truncated_bytes=truncated)))


def invoke(tree, cmd, phase, environment, output):
    return subprocess.run(cmd + [phase], cwd=tree, env=environment, stdout=output,
                          stderr=subprocess.STDOUT, text=True, errors="replace")


def verify(tree, cmd, env, output):
    with tempfile.TemporaryDirectory(dir=tree) as out:
        return invoke(tree, cmd, "verify", {**env, "OS32_VERIFY_OUT": out}, output)


def matches_failure(expected, output):
    if expected.startswith("FAIL "):
        return any(line.endswith(expected) for line in output.splitlines())
    if expected[-1].isdigit():
        return re.search(re.escape(expected) + r"(?!\d)", output) is not None
    return expected in output


def run_mutation(tree, m, row, cmd, env, destination, log):
    def failure(proc):
        print(proc.stdout, end="", file=log)
        save_evidence(tree, destination / m["id"])
        lines = proc.stdout.rstrip().splitlines()
        return lines[-1] if lines else f"verify exited {proc.returncode}"

    start = time.monotonic()
    target = tree / next(m[k] for k in ("remove", "append", "replace") if k in m)
    with tempfile.TemporaryDirectory() as backup:
        saved = Path(backup) / "original"
        try:
            if (tree / "evidence").exists():
                shutil.rmtree(tree / "evidence")
            shutil.copy2(target, saved)
            mutate(tree, m)
            local, call = dict(env), list(cmd)
            if row["id"] == "gfx2_draw_abi":
                local["OS32_GFX2_MUT_TARGET"] = str(tree / ".gfx2-mut" / row["id"] / cmd[-1])
                call.append("--gfx2-mut")
            proc = verify(tree, call, local, subprocess.PIPE)
            if row["id"] == "ppc_link_session" and m["id"] == "sfs_end":
                for line in proc.stdout.splitlines():
                    if line.startswith("SFS media sha256 "):
                        print(m["id"], line, file=log)
            detected = proc.returncode == 1 and matches_failure(m["fail"], proc.stdout)
            result = "RED" if detected else state(proc.returncode)
            if result in ("PASS", "FAIL"):
                result = "UNDETECTED"
            reason = failure(proc) if result != "RED" else None
        except (OSError, ValueError) as exc:
            reason = str(exc)
            print(exc, file=log)
            result = "ERROR"
        finally:
            if saved.exists():
                shutil.copy2(saved, target)
                if "replace" in m:
                    # Rebuild dependents compiled from the previous mutation.
                    target.touch()
        outcome = dict(result=result, seconds=time.monotonic()-start)
        if reason:
            outcome["reason"] = reason
        print(m["id"], result, file=log)
    return outcome


def execute(candidate, row, cpu, config, mutations, env, log, outcomes, destination,
            jobs=1, timing=None):
    with tempfile.TemporaryDirectory() as tmp:
        tree = Path(tmp).resolve()
        shutil.copytree(candidate, tree, dirs_exist_ok=True)
        cmd = [sys.executable, "-B", f'tests/{row["subsystem"]}/{row["id"]}.py', config]

        for phase in ("build", "verify"):
            start = log.tell()
            proc = invoke(tree, cmd, "build", env, log) if phase == "build" else verify(tree, cmd, env, log)
            if proc.returncode:
                save_evidence(tree, destination / "normal")
                with open(log.name, "rb") as stream:
                    end = stream.seek(0, os.SEEK_END)
                    tail = b""
                    while end > start and b"\n" not in tail:
                        size = min(4096, end - start)
                        end = stream.seek(end - size)
                        tail = (stream.read(size) + tail).rstrip()
                lines = tail.decode(errors="replace").splitlines()
                return state(proc.returncode), lines[-1] if lines else f"{phase} exited {proc.returncode}"
        if row["id"] == "x86_pcat_common_compile":
            save_evidence(tree, destination / "normal")
        if not mutations:
            return "PASS", "build and verify passed"
        began = time.monotonic()
        workers = 1
        if row.get("parallel_mutations") in (True, config):
            workers = min(jobs, 8, len(mutations))
        try:
            with ExitStack() as stack:
                trees = [tree]
                for _ in range(workers - 1):
                    extra = Path(stack.enter_context(tempfile.TemporaryDirectory())).resolve()
                    shutil.copytree(tree, extra, symlinks=True, dirs_exist_ok=True)
                    trees.append(extra)
                free = queue.SimpleQueue()
                for item in trees:
                    free.put(item)
                admission = Lock()
                stopped = False

                def one(m):
                    nonlocal stopped
                    with admission:
                        if stopped:
                            return None
                        # Each worker holds at most one tree.
                        own = free.get_nowait()
                    output = io.StringIO()
                    try:
                        outcome = run_mutation(own, m, row, cmd, env, destination, output)
                    except BaseException as exc:
                        # An escaped error can leave the tree unrestored.
                        with admission:
                            stopped = True
                        return None, output.getvalue(), exc
                    free.put(own)
                    return outcome, output.getvalue(), None

                with ThreadPoolExecutor(workers) as pool:
                    for m, completed in zip(mutations, pool.map(one, mutations)):
                        if completed is None:
                            continue
                        outcome, text, error = completed
                        log.write(text)
                        if error is not None:
                            raise error
                        outcomes[m["id"]] = outcome
        finally:
            if timing is not None:
                timing["mutation_wall"] = time.monotonic() - began
    return "PASS", "build and verify passed"


def run_bundle(candidate, plan, args, env, identity):
    start = time.monotonic()
    records = []
    bundle = args.output / f"bundle-{args.bundle or 'all'}.json"
    pending = bundle.with_suffix(".tmp")
    bundle.unlink(missing_ok=True)
    if not plan:
        pending.write_text(json.dumps(dict(identity=identity, records=[], seconds=0)))
        pending.replace(bundle)
    for row, cpu, config in plan:
        began = time.monotonic()
        name = row["id"]
        if not config_component(config):
            raise ValueError(f"invalid configuration directory {config!r}")
        logfile = f"{name}-{config}.log"
        timing = {}
        outcomes = {}
        with (args.output / logfile).open("w") as log:
            exempt = exemption(row, config, args.gate)
            if exempt:
                status, reason = exempt
            else:
                mutations = [m for m in row["mutations"] if args.mutate and m["config"] == config
                             and (not args.mutation or m["id"] in args.mutation)]
                try:
                    destination = clear_row_evidence(args.output, name, config)
                    row_env = env
                    if env.get("OS32_CI_BUNDLE") == "1" and cpu.startswith("x86-"):
                        row_env = env.copy()
                        if config not in row.get("pc98_distribution", ()):
                            row_env.pop("OS32_PRODUCT_DIR", None)
                    status, reason = execute(candidate, row, cpu, config, mutations, row_env, log, outcomes, destination,
                                             jobs=getattr(args, "mutation_jobs", 1), timing=timing)
                except (OSError, ValueError) as exc:
                    status, reason = "ERROR", str(exc)
                print(reason, file=log)
        seconds = time.monotonic()-began - timing.get("mutation_wall", 0.0)
        records.append(dict(id=name, config=config, status=status, reason=reason, seconds=seconds,
                            mutation_wall=timing.get("mutation_wall", 0.0), log=logfile, mutations=outcomes))
        print(name, config, status, f"{seconds:.1f}s", flush=True)
        data = dict(identity=identity, records=records, seconds=time.monotonic()-start)
        pending.write_text(json.dumps(data, indent=2))
        pending.replace(bundle)


def read_bundle(path, identity):
    data = json.loads(path.read_text())
    if data["identity"] != identity:
        raise ValueError("unrelated bundle")
    def duration(value):
        return type(value) in (int, float) and math.isfinite(value) and value >= 0
    if not duration(data["seconds"]) or not isinstance(data["records"], list):
        raise ValueError("invalid bundle")
    for item in data["records"]:
        if not all(isinstance(item[k], str) and item[k]
                   for k in ("id", "config", "status", "reason", "log")):
            raise ValueError("invalid result row")
        if Path(item["log"]).name != item["log"] or not all(
                duration(item.get(key)) for key in ("seconds", "mutation_wall")):
            raise ValueError("invalid result log or duration")
        if not isinstance(item["mutations"], dict):
            raise ValueError("invalid mutation results")
        for result in item["mutations"].values():
            if result["result"] not in ("RED", "UNDETECTED", "ERROR") or not duration(result["seconds"]):
                raise ValueError("invalid mutation outcome")
    return data


def collect(plan, args, identity, plan_errors=(), ci_image=None):
    plan = list(plan)
    owners = {(row["id"], config): bundle for row, bundle, config in plan}
    records = {}
    errors = list(plan_errors)
    durations = {}
    warnings = []
    paths = ([args.output / f"bundle-{args.bundle or 'all'}.json"] if getattr(args, "command", "") == "run"
             else sorted(args.output.glob("bundle-*.json")))
    for path in paths:
        try:
            data = read_bundle(path, identity)
        except (ValueError, KeyError, TypeError, OSError) as exc:
            errors.append(f"{path.name}: {exc}")
            continue
        durations[path.stem] = data["seconds"]
        for item in data["records"]:
            key = item["id"], item["config"]
            if key in owners and path.stem not in ("bundle-all", f"bundle-{owners[key]}"):
                errors.append(f"{path.name}: misplaced {key}")
            if key in records:
                errors.append(f"duplicate {key}")
            records[key] = item
    table = []
    totals = defaultdict(Counter)
    rc = 0
    failed = []
    print("| Check | Configuration | Status | Seconds | Reason | Log |")
    print("|---|---|---|---:|---|---|")
    for row, bundle, config in plan:
        name = row["id"]
        item = records.pop((name, config), None)
        if item is None:
            item = dict(id=name, config=config, status="NOT_RUN", reason="missing row",
                        seconds=0, mutation_wall=0, log="", mutations={})
        status = item["status"]
        exempt = exemption(row, config, args.gate)
        applicable = exempt is None
        allowed = ("PASS", "FAIL", "ERROR", "NOT_RUN") if applicable else (exempt[0], "NOT_RUN")
        if status not in allowed or (exempt and status == exempt[0] and item["reason"] != exempt[1]):
            item.update(status="ERROR", reason=f"unjustified status {status}")
        status = item["status"]
        rc = max(rc, 2 if status == "ERROR" else int(status in ("FAIL", "NOT_RUN")))
        table.append(item)
        reason = item["reason"].replace("|", "&#124;").replace("\n", " ")
        print(f'| {name} | {config} | {status} | {item["seconds"]:.1f} | {reason} | {item["log"]} |')
        required = {m["id"] for m in row["mutations"] if m["config"] == config and applicable
                    and (not args.mutation or m["id"] in args.mutation)}
        stats = totals[name]
        stats["declared"] += len(required)
        observed = item["mutations"]
        if observed.keys() - (required if args.mutate else set()):
            errors.append(f"unexpected mutations {name} {config}")
        stats["mutation_wall"] += item["mutation_wall"]
        stats["executed"] += len(observed)
        for outcome in observed.values():
            stats["red"] += outcome["result"] == "RED"
            stats["seconds"] += outcome["seconds"]
            if outcome["result"] == "ERROR":
                rc = 2
        cpu = bundle.partition("-")[0]
        if cpu in ("x86", "ppc") and status != "DEFERRED":
            weight = row.get(f"{cpu}_seconds", {}).get(config)
            seconds = item["seconds"] + item["mutation_wall"]
            if weight is None:
                warnings.append(dict(kind="unmeasured", target=f"{name}/{config}", seconds=seconds, weight=None))
            elif status == "PASS" and seconds >= 60 and seconds > 3 * weight:
                warnings.append(dict(kind="over", target=f"{name}/{config}", seconds=seconds, weight=weight))
        missing = required - observed.keys() if args.mutate else set()
        item["missing_mutations"] = sorted(missing)
        broken = missing or any(m["result"] != "RED" for m in observed.values())
        if broken:
            rc = max(rc, 1)
        if broken or status in ("FAIL", "ERROR", "NOT_RUN"):
            failed.append(item)
    if getattr(args, "github_output", None):
        with args.github_output.open("a") as output:
            print("failure_logs<<END_LOGS", file=output)
            for item in table:
                if (item["status"] in ("FAIL", "ERROR")
                        or any(m["result"] != "RED" for m in item["mutations"].values())):
                    print(args.output.resolve() / item["log"], file=output)
            print("END_LOGS", file=output)
    if records:
        errors.append(f"unexpected rows {list(records)}")
    if errors:
        rc = 2
        print("\n" + "\n".join(errors))
    counts = Counter(item["status"] for item in table)
    print("\n" + ", ".join(f"{s} {counts[s]}" for s in STATES))
    print("\n| Check | Declared | Executed | RED | Mutation seconds | Mutation wall |")
    print("|---|---:|---:|---:|---:|---:|")
    for name, stats in totals.items():
        print(f'| {name} | {stats["declared"]} | {stats["executed"]} | {stats["red"]} | {stats["seconds"]:.1f} | {stats["mutation_wall"]:.1f} |')
    for item in failed:
        print(f'\n{item["id"]} {item["config"]} — {item["reason"]}')
        for mid, outcome in item["mutations"].items():
            if outcome.get("reason"):
                print(mid, outcome["result"], outcome["reason"])
        if item["missing_mutations"]:
            print("Missing mutations:", ", ".join(item["missing_mutations"]))
        logfile = args.output / item["log"]
        if logfile.is_file():
            with logfile.open(errors="replace") as stream:
                print("".join("    " + line for line in deque(stream, maxlen=12)).rstrip())
    print()
    for item in sorted(table, key=lambda item: -(item["seconds"] + item["mutation_wall"]))[:5]:
        print("slow", item["id"], item["config"], f'{item["seconds"] + item["mutation_wall"]:.1f}s')
    print("mode", "with mutations" if args.mutate else "normal", "bundle seconds", durations)
    print(f"{len(table)} rows rc={rc}")
    for bundle, seconds in durations.items():
        if seconds > BUNDLE_SECONDS:
            warnings.append(dict(kind="budget", target=bundle, seconds=seconds, weight=BUNDLE_SECONDS))
    print("\n| Weight warning | Check/config or bundle | Seconds | Weight or budget |")
    print("|---|---|---:|---:|")
    for warning in warnings:
        weight = warning["weight"]
        print(f'| {warning["kind"]} | {warning["target"]} | {warning["seconds"]:.1f} | {weight if weight is not None else "—"} |')
    (args.output / "summary.json").write_text(json.dumps(dict(identity=identity, rows=table, ci_image=ci_image,
        selection=getattr(args, "impact", None), mutations=totals, durations=durations, weight_warnings=warnings, errors=errors, rc=rc), indent=2))
    return rc


def job_errors(jobs, selected, entries, consumers):
    families = {entry["bundle"].split("-")[0] for entry in entries}
    required = dict(plan=True, artifacts=selected["pc98"] != "none", powerpc=bool(selected["powerpc"]))
    required.update({f"checks-{cpu}": cpu in families for cpu in ("host", "ppc")})
    early, late = split_x86(entries, consumers)
    outputs = jobs.get("plan", {}).get("outputs", {})
    errors = []
    for phase, names in (("early", early), ("late", late)):
        required[f"checks-x86-{phase}"] = bool(names)
        key = f"x86_{phase}"
        try:
            actual = json.loads(outputs.get(key))
        except (ValueError, TypeError):
            actual = None
        if actual != names:
            errors.append(f"{key}: expected {names}, got {actual}")
    if late and (selected["pc98"] != "distribution" or not jobs.get("artifacts", {}).get("outputs", {}).get("name")):
        errors.append("missing PC-98 distribution or artifact name")
    for job, active in required.items():
        wanted = "success" if active else "skipped"
        observed = jobs.get(job, {}).get("result", "missing")
        print(f"{job}: {observed} (expected {wanted})")
        if observed != wanted:
            errors.append(f"{job}: expected {wanted}, got {observed}")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["lint", "plan", "run", "collect"])
    parser.add_argument("--mutate", action="store_true")
    parser.add_argument("--mutation", action="append", help="with --mutate, run only this mutation id (repeatable)")
    parser.add_argument("--mutation-jobs", type=int)
    parser.add_argument("--class", dest="classes", action="append")
    parser.add_argument("--check", action="append")
    configs = parser.add_mutually_exclusive_group()
    configs.add_argument("--config")
    configs.add_argument("--all-configs", action="store_true", help="run all configurations of the requested check")
    parser.add_argument("--bundle")
    parser.add_argument("--gate", choices=["push", "main", "weekly"], default="main")
    parser.add_argument("--output", type=Path, default=Path("build/out/check-results"))
    parser.add_argument("--github-output", type=Path)
    parser.add_argument("--base", default=os.getenv("OS32_CI_BASE"))
    parser.add_argument("--full", action="store_true", default=os.getenv("GITHUB_EVENT_NAME") == "workflow_dispatch")
    parser.add_argument("--plan-file", type=Path)
    parser.add_argument("--update-legacy-codes", action="store_true")
    args = parser.parse_args()
    if args.update_legacy_codes and args.command != "lint":
        parser.error("--update-legacy-codes needs lint")
    if args.command == "run":
        if args.mutation_jobs is None:
            args.mutation_jobs = int(os.getenv("OS32_MUTATION_JOBS", os.cpu_count() or 1))
        if args.mutation_jobs < 1:
            raise ValueError("mutation jobs must be a positive integer")
    args.output = args.output.resolve()
    rows = load(ROOT)
    # Hosted plans and collection run without a checkout. Their bundles must fetch it.
    if args.command == "run" and not args.plan_file and not (ROOT / "os32-userland/Makefile").is_file():
        for row in rows:
            kept = [m for m in row["mutations"]
                    if not m.get("replace", "").startswith("os32-userland/")]
            if args.mutate and (row["id"] in (args.check or [])) and len(kept) < len(row["mutations"]):
                print(f'{row["id"]}: {len(row["mutations"]) - len(kept)} mutations need os32-userland')
            row["mutations"] = kept
            if row["id"] in {"utils_external", "ime_result", "df_space", "osriview_result",
                             "imgconv_result", "imgview_result"}:
                row["unavailable"] = "os32-userland missing: git submodule update --init os32-userland"
    if args.classes:
        if args.command != "run":
            parser.error("--class needs run")
        if not args.config:
            args.all_configs = True
        for group in args.classes:
            ids = [row["id"] for row in rows if row["class"] == group and row["gates"]]
            if not ids:
                parser.error(f"unknown or empty class: {group}")
            args.check = (args.check or []) + ids
    if args.mutation and (args.command != "run" or not args.mutate or not args.check):
        raise ValueError("--mutation needs run --check ID --mutate")
    consumers = pc98_consumers(rows)
    if args.check and set(args.check).difference(row["id"] for row in rows):
        raise ValueError("no matching check configuration")
    known = {m["id"] for row in rows if row["id"] in (args.check or ()) for m in row["mutations"]}
    if set(args.mutation or ()) - known:
        raise ValueError(f"unknown mutation {sorted(set(args.mutation) - known)}")
    plan = list(selection(rows, args))
    if not plan:
        raise ValueError("no matching check configuration")
    if args.command == "lint":
        legacy_codes(ROOT, rows, args.update_legacy_codes)
        mutation_targets(ROOT, rows)
        host_modules(ROOT, rows)
        machine_includes(ROOT)
        print(f"PASS registry {len(rows)} checks")
        return 0
    args.output.mkdir(parents=True, exist_ok=True)
    commit, epoch = subprocess.check_output(["git", "log", "-1", "--format=%H %ct"], cwd=ROOT, text=True).split()
    identity = dict(sha=commit, kapi_base=os.getenv("OS32_KAPI_BASE"), run=os.getenv("GITHUB_RUN_ID", "local"),
                    attempt=os.getenv("GITHUB_RUN_ATTEMPT", "1"), mutate=args.mutate, gate=args.gate)
    all_args = argparse.Namespace(check=None, config=None, bundle=None)
    expected = manifest(selection(rows, all_args), identity)
    plan_errors = []
    if args.base:
        selected = comparison(ROOT, rows, args.base, commit, args.full, gate=args.gate)
        args.impact = selected
        expected.update(base=args.base, selection=selected)
        keys = {tuple(key) for key in selected["entries"]}
        expected["entries"] = [entry for entry in expected["entries"] if (entry["id"], entry["config"]) in keys]
        plan = [entry for entry in plan if (entry[0]["id"], entry[2]) in keys]
    if args.gate != "weekly" and not args.check:
        weekly = weekly_configurations(rows)
        plan = [entry for entry in plan if (entry[0]["id"], entry[2]) not in weekly]
        expected["entries"] = [entry for entry in expected["entries"]
                               if (entry["id"], entry["config"]) not in weekly]
    ci_image = None
    if args.command == "collect" and os.getenv("OS32_CI_COLLECT") == "1":
        if not args.base or not args.plan_file or not os.getenv("OS32_JOB_RESULTS"):
            raise ValueError("CI collect requires base, --plan-file and OS32_JOB_RESULTS")
        wanted = {f"bundle-{e['bundle']}.json" for e in expected["entries"]}
        found = {path.name for path in args.output.glob("bundle-*.json")}
        if wanted != found:
            plan_errors.append(f"bundle files: missing {sorted(wanted-found)}, extra {sorted(found-wanted)}")
    if args.base and args.command == "collect":
        for key, reason in (selected["skipped"] | selected["omitted_products"]).items():
            print(f"Skipped {key}: {reason}")
        jobs = json.loads(os.environ["OS32_JOB_RESULTS"]) if "OS32_JOB_RESULTS" in os.environ else None
        if jobs is not None:
            ci_image = jobs.get("plan", {}).get("outputs", {}).get("ci_image")
            plan_errors.extend(job_errors(jobs, selected, expected["entries"], consumers))
    registered_count = len(plan)
    plan = local_plan(rows, plan, args)
    keys = {(row["id"], config) for row, _, config in plan}
    filtered = dict(expected, entries=[
        entry for entry in expected["entries"] if (entry["id"], entry["config"]) in keys])
    if args.plan_file:
        try:
            if json.loads(args.plan_file.read_text()) not in (expected, filtered):
                raise ValueError("plan differs from candidate registration or run identity")
        except (OSError, ValueError) as exc:
            if args.command != "collect":
                raise
            plan_errors.append(str(exc))
    if args.command == "plan":
        if args.github_output:
            early, late = split_x86(filtered["entries"], consumers)
            if late and filtered.get("selection", {}).get("pc98") != "distribution":
                raise ValueError(f"PC-98 distribution required for {late}")
            with args.github_output.open("a") as output:
                for key, names in (("x86_early", early), ("x86_late", late)):
                    print(key + "=" + json.dumps(names, separators=(",", ":")), file=output)
        (args.output / "plan.json").write_text(json.dumps(filtered, ensure_ascii=False, indent=2))
        print(json.dumps(sorted({entry["bundle"] for entry in filtered["entries"]})))
        return 0
    if not args.plan_file:
        output_plan = filtered if len(plan) < registered_count else expected
        (args.output / "plan.json").write_text(json.dumps(output_plan, ensure_ascii=False, indent=2))
    if args.command == "collect":
        return collect(plan, args, identity, plan_errors, ci_image)
    if os.getenv("OS32_CI_BUNDLE") == "1" and args.bundle and args.bundle.startswith("x86-"):
        directory = os.getenv("OS32_PRODUCT_DIR")
        if bool(keys & consumers) != bool(directory):
            raise ValueError(f"{args.bundle}: PC-98 distribution does not match selected rows")
        if directory and not (Path(directory) / "pc98/SHA256SUMS").is_file():
            raise ValueError(f"{args.bundle}: missing PC-98 SHA256SUMS")
    clear_selected_evidence(plan, args)
    try:
        check_prerequisites(plan, args, identity)
    except MissingPrerequisites as exc:
        return collect(plan, args, identity, [str(exc)])
    env = os.environ.copy()
    env.pop("OS32_GFX2_MUT_TARGET", None)
    cross_bin = Path(env.get("CROSS_DIR", Path.home() / "opt/cross")) / "bin"
    env["PATH"] = str(cross_bin) + os.pathsep + env.get("PATH", os.defpath)
    for key in ("MAKEFLAGS", "MFLAGS", "GNUMAKEFLAGS", "MAKEOVERRIDES"):
        env.pop(key, None)
    short_sha = subprocess.check_output(["git", "rev-parse", "--short=7", "HEAD"], cwd=ROOT, text=True).strip()
    env.update(OS32_CHECK_REPOSITORY=str(ROOT), OS32_BUILD_COMMIT=short_sha, SOURCE_DATE_EPOCH=epoch, TZ="UTC", LC_ALL="C",
               PYTHONDONTWRITEBYTECODE="1")
    with tempfile.TemporaryDirectory() as tmp:
        candidate = Path(tmp)
        if plan:
            snapshot(candidate)
        with tempfile.TemporaryDirectory() as cache, tempfile.TemporaryDirectory() as cargo:
            env["OS32_CHECK_CARGO_DIR"] = cargo
            env["OS32_MEDIA_ROOT_CACHE"] = cache
            run_bundle(candidate, plan, args, env, identity)
    return collect(plan, args, identity)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ImportError, ValueError, KeyError, TypeError) as exc:
        print(exc, file=sys.stderr)
        sys.exit(2)
