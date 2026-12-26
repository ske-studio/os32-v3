#!/usr/bin/env python3
"""Verify the integration push evidence for a fast-forward to main."""
import argparse
import hashlib
import io
import zipfile
import itertools
import json
import os
import re
import subprocess
import sys
from urllib.parse import urlencode
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.impact import PPC, comparison, comparison_inputs, weekly_configurations
from tools.ownership import OwnershipError
from tests.support.registry import GENERATED, exemption, joined, load, validate


def command(*args, timeout=30):
    return subprocess.check_output(args, timeout=timeout)


def api(endpoint):
    return json.loads(command('gh', 'api', endpoint))


def number(value):
    if type(value) is not int or value < 1:
        raise ValueError(f'invalid GitHub identifier or attempt: {value!r}')
    return value


def pages(endpoint, field, query):
    rows = []
    seen = set()
    total = None
    for page in itertools.count(1):
        data = api(endpoint + '?' + urlencode(dict(query, per_page=100, page=page)))
        count = data['total_count']
        batch = data[field]
        if type(count) is not int or count < 0 or (total is not None and total != count):
            raise ValueError(f'{field}: invalid or changing total_count')
        total = count
        if not isinstance(batch, list) or len(batch) != min(100, total - len(rows)):
            raise ValueError(f'{field}: incomplete page {page}')
        for row in batch:
            ident = number(row['id'])
            if ident in seen:
                raise ValueError(f'{field}: repeated id {ident}')
            seen.add(ident)
        rows.extend(batch)
        if len(rows) == total:
            return rows


def eligible(run, repo, sha, workflow, prefix):
    return (run['head_repository']['full_name'] == repo and run['head_sha'] == sha
            and number(run['workflow_id']) == workflow and run['event'] == 'push'
            and run['head_branch'].startswith(prefix) and run['status'] == 'completed'
            and run['conclusion'] == 'success')


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def medium_digest(base, run, artifacts, boot, artifact_id):
    sha = run['head_sha']
    if boot['machine'] == 'pc98':
        name = f"os32-{run['head_branch'].replace('/', '-')}-{sha[:7]}"
        filenames = {'os32_boot.d88', 'os32_boot.img', 'os32_boot144.img', 'os32_install.iso'}
    elif boot['machine'] == 'powermac' and boot['image'] in ('core', 'link', 'sh', 'link-sh', 'powermac', 'neg1'):
        name = f"ppc-{boot['image']}-{sha}"
        filenames = {'boot.iso'}
    else:
        raise ValueError('unrecognized boot machine or image')
    name += f"-a{run['run_attempt']}"
    matches = [row for row in artifacts if row['name'] == name and not row['expired']
               and row['id'] == artifact_id]
    if len(matches) != 1 or boot['filename'] not in filenames:
        raise ValueError('boot medium does not identify a unique artifact')
    artifact, = matches
    # Allow one minute per MiB on slow links, with a three-minute minimum.
    timeout = max(180, 60 * (1 + artifact['size_in_bytes'] // (1024 * 1024)))
    archive = command('gh', 'api', f"{base}/artifacts/{artifact['id']}/zip", timeout=timeout)
    if artifact['digest'] != 'sha256:' + hashlib.sha256(archive).hexdigest():
        raise ValueError('downloaded artifact digest mismatch')
    with zipfile.ZipFile(io.BytesIO(archive)) as bundle:
        with bundle.open(boot['filename']) as medium:
            return hashlib.file_digest(medium, 'sha256').hexdigest()


def verify_boot(base, run, artifacts, pc98_plan, boot):
    if boot['machine'] == 'pc98':
        # Distribution records written before U30 implicitly describe an HDD boot.
        kind = boot.get('boot_kind', 'hdd')
        if (pc98_plan, kind) not in (('distribution', 'hdd'), ('fd', 'fd')):
            raise ValueError('PC-98 boot kind differs from selection plan')
        if kind == 'hdd':
            count = boot.get('selftest_fail')
            if type(count) is not int or count != 0:
                raise ValueError('PC-98 requires selftest_fail=0')
        else:
            commit = boot.get('ver_commit')
            if not isinstance(commit, str) or not re.fullmatch('[0-9a-f]{7,40}', commit) or not run['head_sha'].startswith(commit):
                raise ValueError('FD ver Commit differs from candidate')
            if (boot.get('filename') != 'os32_boot.d88' or boot.get('ver_loader') != 'FD'
                    or not re.fullmatch('[0-9a-fA-F]{8}', boot.get('ver_image_crc', ''))):
                raise ValueError('FD boot requires candidate D88, Image CRC and FD loader')
    rid, attempt = number(boot['run_id']), number(boot['attempt'])
    artifact_id = number(boot['artifact_id'])
    if rid != run['id'] or attempt != run['run_attempt']:
        raise ValueError('boot run or attempt does not match candidate')
    if (medium_digest(base, run, artifacts, boot, artifact_id) != boot['sha256']
            or boot['result'] != 'success' or not boot['reached']
            or not Path(boot['log']).is_file() or digest(boot['media']) != boot['sha256']):
        raise ValueError('invalid boot evidence')


def artifact_json(base, artifacts, name, filename):
    matches = [row for row in artifacts if row["name"] == name and not row["expired"]]
    if len(matches) != 1:
        raise ValueError(f"missing unique selection plan or summary artifact {name}")
    artifact, = matches
    data = command("gh", "api", f"{base}/artifacts/{number(artifact['id'])}/zip")
    if artifact["digest"] != "sha256:" + hashlib.sha256(data).hexdigest():
        raise ValueError(f"{name}: artifact digest mismatch")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        return json.loads(archive.read(filename))


LANDED = Path.home() / "os32-tmp/landed"
HEX = r"[0-9a-f]{64}"


def trial_rows(previous, sha):
    path = "tests/registry.toml"
    raw = command("git", "diff", "--raw", "--no-renames", "--ignore-submodules=none", "-z", previous, sha, "--")
    meta, name, rest = raw.split(b"\0", 2)
    if rest or name != path.encode() or meta.split()[-1] != b"M":
        raise ValueError("expected only the registry modification")
    if meta.split()[:2] != [b":100644", b"100644"]:
        raise ValueError("unexpected registry mode")
    before, after = (command("git", "show", f"{rev}:{path}") for rev in (previous, sha))
    header = b'[[check]]\nid = "landing_evidence"\n'
    if len(re.findall(b"(?m)^" + re.escape(header), before)) != 1:
        raise ValueError("missing unique trial check")
    if before.replace(header, header + b"parallel_mutations = true\n") != after:
        raise ValueError("unexpected trial edit")
    versions = []
    for rev, blob, marked in ((previous, before, False), (sha, after, True)):
        generated = command("git", "show", f"{rev}:{GENERATED}")
        rows = validate(joined(blob.decode(), generated.decode()))
        row, = (r for r in rows if r["id"] == "landing_evidence")
        if (row["arch"] != {"host": ["local"]} or row["environment"] != "python-yaml"
                or ("parallel_mutations" in row) != marked):
            raise ValueError("invalid trial registration")
        versions.append(rows)
    if versions[1] != load(ROOT):
        raise ValueError("candidate registration differs from HEAD")
    return versions


def publications(run, artifacts):
    sha = run["head_sha"]
    names = [f"os32-{run['head_branch'].replace('/', '-')}-{sha[:7]}", *(f"ppc-{p}-{sha}" for p in PPC)]
    for name in names:
        item, = (a for a in artifacts if a["name"] == f"{name}-a{run['run_attempt']}")
        if item["expired"] is not False:
            raise ValueError(f"expired publication {name}")


def bound(ff, trial, data):
    number(ff["run_id"])
    number(ff["attempt"])
    return (all(ff[k] == v for k, v in trial.items())
            and hashlib.sha256(data).hexdigest() == ff["evidence_sha256"])


def baseline(repo, previous, trial, rows):
    def stored(name):
        path = LANDED / previous / name
        if path.resolve() != path or not path.is_file() or path.stat().st_nlink != 1:
            raise ValueError(f"invalid stored file {path}")
        return path

    ff = json.loads(stored("ff.json").read_bytes())
    data = stored("evidence.json").read_bytes()
    original = json.loads(data)
    base, logs = ff["base"], ff["log_sha256"]
    if (trial.keys() != {"sha", "run_id", "attempt", "ci_image"} or trial["sha"] != previous
            or not re.fullmatch(r"ghcr\.io/ske-studio/os32-ci@sha256:" + HEX, trial["ci_image"])
            or not re.fullmatch("[0-9a-f]{40}", base) or base == previous or "trial" in original
            or not bound(ff, trial, data) or not isinstance(logs, list) or len(logs) != len(original["boots"])
            or number(trial["run_id"]) != original["run_id"] or number(trial["attempt"]) != original["attempt"]):
        raise ValueError("invalid baseline record")
    for i, boot in enumerate(original["boots"]):
        for key in ("media", "log"):
            boot[key] = stored(f"boots/{i}/{key}")
        if digest(boot["log"]) != logs[i]:
            raise ValueError("stored log mismatch")
    failures = verify(repo, previous, original, previous=base, rows=rows, image=trial["ci_image"])
    if failures:
        raise ValueError(failures[0])
    return base


def boot_reasons(previous, sha, plan):
    """U150: only waive evidence for known non-boot inputs of the selected media."""
    if not plan["powerpc"] and plan["pc98"] == "none":
        return []
    changes, inventory, removed = comparison_inputs(ROOT, previous, sha)
    if not changes or inventory is None:
        return list(changes) or ["(empty diff)"]
    # comparison_inputs splits renames into deletion and addition.
    reasons = list(removed)
    for path, status in changes.items():
        if status == "D":
            continue
        try:
            owner = inventory.lookup(path)
        except OwnershipError:
            reasons.append(path)
            continue
        kind = plan["paths"].get(path)
        if status in ("A", "M") and not path.startswith(("build/", "sdk/")):
            if kind == "docs":
                continue
            if path.startswith("tests/") and (kind in ("checks", "registry", "gate")
                    or kind == "full" and path.endswith(".py") and owner["kind"] == "開発・検査用実装"):
                continue
            if status == "M" and path in ("apps", "game", "os32-userland"):
                continue
            if path.startswith("docs/manpages/") and path.endswith(".1"):
                continue
            if (kind == "product" and not owner["public"]
                    and path.startswith(("userland/cmds/", "userland/diag/", "userland/gshell/src/",
                                         "userland/rust/gui_demo/src/"))
                    and path.endswith((".c", ".h", ".rs", ".asm", ".S"))):
                continue
        reasons.append(path)
    return reasons


def planned_boots(base, run, artifacts, previous=None, rows=None, image=None, trial=False):
    sha, attempt = run["head_sha"], run["run_attempt"]
    plan = artifact_json(base, artifacts, f"plan-{attempt}", "plan.json")
    previous = previous or command("git", "rev-parse", "origin/main").decode().strip()
    command("git", "merge-base", "--is-ancestor", previous, sha)
    identity = dict(sha=sha, kapi_base=previous, run=str(run["id"]), attempt=str(attempt),
                    mutate=True, gate="main")
    rows = rows or load(ROOT)
    expected = comparison(ROOT, rows, previous, sha, False, gate="main")
    if image is not None and (expected["pc98"] != "distribution" or expected["powerpc"] != list(PPC)
                              or not expected["sdk"] or not expected["userland"]):
        raise ValueError("incomplete product selection")
    weekly = weekly_configurations(rows)
    candidate_entries = [key for key in expected["entries"] if tuple(key) not in weekly]
    if trial and (expected["full"] or sorted(candidate_entries) != [
            ["landing_evidence", "local"], ["registry_fields", "local"], ["test_registration", "local"]]):
        raise ValueError("unexpected trial selection")
    if (plan["identity"] != identity or plan["base"] != previous or plan["selection"] != expected
            or [[e["id"], e["config"]] for e in plan["entries"]] != candidate_entries):
        raise ValueError("candidate selection plan differs from current main comparison")
    summary = artifact_json(base, artifacts, f"verified-{sha}-a{attempt}", "summary.json")
    if image is not None and summary["ci_image"] != image:
        raise ValueError("different CI image")
    if (type(summary["rc"]) is not int or summary["rc"] != 0 or summary["errors"] != []
            or summary["identity"] != identity or summary["selection"] != expected
            or [[r["id"], r["config"]] for r in summary["rows"]] != candidate_entries):
        raise ValueError("candidate collection differs from successful expected plan")
    registry = {row["id"]: row for row in rows}
    for entry, result in zip(plan["entries"], summary["rows"]):
        row = registry[result["id"]]
        config = result["config"]
        exempt = exemption(row, config, "main")
        applicable = exempt is None
        passed = applicable and result["status"] == "PASS"
        if not passed and (result["status"], result["reason"]) != exempt:
            raise ValueError("unsuccessful selected check")
        mutations = {m["id"] for m in row["mutations"] if applicable and m["config"] == config}
        if sorted(entry["mutations"]) != sorted(mutations):
            raise ValueError("candidate plan mutation set differs from registration")
        if (result["mutations"].keys() != mutations
                or any(m["result"] != "RED" for m in result["mutations"].values())):
            raise ValueError("unsuccessful selected mutations")
    machines = set()
    if expected["pc98"] != "none":
        machines.add("pc98")
    if expected["powerpc"]:
        machines.add("powermac")
    optional = not trial and image is None and not boot_reasons(previous, sha, expected)
    return machines, expected["pc98"], optional


def verify(repo, sha, evidence, *, trial=False, previous=None, rows=None, image=None):
    workflow = 'restructure-build.yml'
    base = f'repos/{repo}/actions'
    ident = number(api(f'{base}/workflows/{workflow}')['id'])
    rid = number(evidence['run_id'])
    attempt = number(evidence['attempt'])
    run = api(f'{base}/runs/{rid}')
    if (not eligible(run, repo, sha, ident, 'wt/int-') or number(run['id']) != rid
            or number(run['run_attempt']) != attempt
            or evidence['sha'] != sha):
        raise ValueError('candidate SHA or successful latest run attempt does not match')
    artifacts = pages(f'{base}/runs/{rid}/artifacts', 'artifacts', {})
    marker = f"verified-{sha}-a{attempt}"
    if sum(row["name"] == marker and not row["expired"] for row in artifacts) != 1:
        raise ValueError("candidate artifact is BUILT, VERIFIED required")
    if trial:
        if evidence["boots"] != []:
            raise ValueError("trial requires empty boots")
        previous = command("git", "rev-parse", "origin/main").decode().strip()
        command("git", "merge-base", "--is-ancestor", previous, sha)
        old_rows, rows = trial_rows(previous, sha)
        record = evidence["trial"]
        image = record["ci_image"]
        publications(run, artifacts)  # C
    elif image is not None:
        publications(run, artifacts)  # B
    required, pc98_plan, optional = planned_boots(base, run, artifacts, previous, rows, image, trial)
    if trial:
        return baseline(repo, previous, record, old_rows)
    machines = set()
    for boot in evidence['boots']:
        machine = boot['machine']
        if boot['sha'] != sha:
            raise ValueError('both boot records must be from the candidate')
        verify_boot(base, run, artifacts, pc98_plan, boot)
        machines.add(machine)
    if optional:
        required = required.intersection(machines)
    if machines != required:
        return [f"candidate boot records required for {sorted(required)}"]
    return []


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('sha', nargs='?')
    parser.add_argument('--trial-only', action='store_true')
    parser.add_argument('--evidence-root', type=Path, default=Path.cwd())
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--evidence', type=Path)
    mode.add_argument('--needs-boot', metavar='BASE', help='preview BASE to SHA (default HEAD) without Actions')
    args = parser.parse_args()
    try:
        if args.needs_boot is not None:
            if args.trial_only:
                parser.error('--trial-only requires --evidence')
            sha = args.sha or 'HEAD'
            command('git', 'merge-base', '--is-ancestor', args.needs_boot, sha)
            plan = comparison(ROOT, load(ROOT), args.needs_boot, sha, False)
            reasons = boot_reasons(args.needs_boot, sha, plan)
            print('needs-boot=yes' if reasons else 'needs-boot=no', *reasons, sep='\n')
            return 0
        if not re.fullmatch('[0-9a-f]{40}', args.sha or ''):
            raise ValueError('expected a full candidate SHA')
        if Path.cwd() != ROOT or command("git", "rev-parse", "HEAD").decode().strip() != args.sha:
            raise ValueError("run the candidate verifier at the candidate HEAD")
        if command("git", "status", "--porcelain"):
            raise ValueError("candidate worktree has uncommitted changes")
        evidence = json.loads(args.evidence.read_text())
        if args.trial_only != ("trial" in evidence):
            raise ValueError("trial evidence requires --trial-only and vice versa")
        for boot in evidence["boots"]:
            for key in ("media", "log"):
                boot[key] = str(args.evidence_root / boot[key])
        repo = os.environ.get('GITHUB_REPOSITORY') or command(
            'gh', 'repo', 'view', '--json', 'nameWithOwner', '--jq', '.nameWithOwner').decode().strip()
        result = verify(repo, args.sha, evidence, trial=args.trial_only)
        if args.trial_only:
            trial = evidence["trial"]
            print(f"TRIAL_OK {args.sha} run={evidence['run_id']} attempt={evidence['attempt']} "
                  f"boots_skipped=pc98,powermac baseline={trial['sha']} base={result} "
                  f"baseline_run={trial['run_id']} baseline_attempt={trial['attempt']} ci_image={trial['ci_image']}")
            return 0
        failures = result
    except (zipfile.BadZipFile, RuntimeError, OSError, ValueError, KeyError, TypeError, AttributeError, subprocess.SubprocessError, yaml.YAMLError) as exc:
        failures = [str(exc)]
    for error in failures:
        print(error, file=sys.stderr)
    if not failures:
        print(f"ACCEPTED {args.sha} run={evidence['run_id']} attempt={evidence['attempt']}")
    return int(bool(failures))


if __name__ == '__main__':
    sys.exit(main())
