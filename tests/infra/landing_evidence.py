"""Exercise the integration verdict with synthetic API replies."""
import hashlib
import io
import json
from pathlib import Path
import os
import subprocess
import sys
import tomllib
import tempfile
import zipfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.impact import impact
from tests.support.media import Failure, main
from tools.ownership import Inventory
from tools.ci import land_gate as gate


def selection_artifact(run, docs_verdict=None):
    previous = "b" * 40
    rows = '[[check]]\nid = "example"\ngates = ["main"]\nweekly_only = ["weekly"]\nmutations = []'
    expected = dict(pc98="none", powerpc=["core"], entries=[["example", "core"], ["example", "weekly"]],
                    skipped={"other/local": "outside changed ownership and registered inputs"})
    plan = dict(base=previous, selection=expected.copy(), entries=[dict(id="example", config="core")],
                identity=dict(sha=run["head_sha"], kapi_base=previous, run="19", attempt="2",
                              gate="main", mutate=True))

    summary = dict(rc=0, errors=[], selection=expected, identity=plan["identity"],
                   rows=[dict(id="example", config="core", status="PASS", reason="", mutations={})])

    def compare(root, registry, base, sha, force, gate="main"):
        if root != ROOT or gate != "main" or base != previous:
            raise Failure("wrong candidate comparison")
        if docs_verdict is not None:
            return impact(registry, ["docs/INDEX.md"], inventory, force)
        return expected

    if docs_verdict is not None:
        inventory = Inventory(ROOT)
        rows = """[[check]]
id = "docs_fixture"
class = "devtool"
subsystem = "tools"
gates = ["main"]
mutations = []
arch = {host = ["local"]}
environment = "python-yaml"
sources = []
spec = {path = "docs/INDEX.md"}
"""
        expected = compare(ROOT, tomllib.loads(rows)["check"], previous, run["head_sha"], False)
        plan.update(selection=expected, entries=[dict(id="docs_fixture", config="local", mutations=[])])
        summary.update(selection=expected,
                       rows=[dict(id="docs_fixture", config="local", status="PASS", reason="", mutations={})])

    def read_plan():
        base = f"repos/{run['head_repository']['full_name']}/actions" if docs_verdict is not None else ""
        commands = {("git", "rev-parse", "origin/main"): previous.encode(),
                    ("git", "merge-base", "--is-ancestor", previous, run["head_sha"]): b""}
        artifacts = []
        for ident, name, filename, payload in (
                (42, "plan-2", "plan.json", plan),
                (43, f"verified-{run['head_sha']}-a2", "summary.json", summary)):
            contents = io.BytesIO()
            with zipfile.ZipFile(contents, "w") as archive:
                archive.writestr(filename, json.dumps(payload))
            data = contents.getvalue()
            artifacts.append(dict(name=name, expired=False, id=ident,
                                  digest="sha256:" + hashlib.sha256(data).hexdigest()))
            commands["gh", "api", f"{base}/artifacts/{ident}/zip"] = data
        with patch.object(gate, "command", side_effect=lambda *args: commands[args]), \
             patch.object(gate, "load", return_value=tomllib.loads(rows)["check"]), \
             patch.object(gate, "boot_reasons", return_value=["kernel"]), \
             patch.object(gate, "comparison", side_effect=compare):
            if docs_verdict is not None:
                return docs_verdict(artifacts)
            return gate.planned_boots(base, run, artifacts)

    if docs_verdict is not None:
        if read_plan():
            raise Failure("empty docs boot evidence rejected")
        return

    rows = rows.replace("mutations = []", 'mutations = [{id="required_red", config="core"}]')
    plan["entries"][0]["mutations"] = ["required_red"]
    try:
        read_plan()
    except ValueError as exc:
        if "unsuccessful selected mutations" not in str(exc):
            raise
    else:
        raise Failure("missing required RED accepted")
    summary["rows"][0]["mutations"] = {"required_red": {"result":"RED"}}
    if read_plan() != ({"powermac"}, "none", False):
        raise Failure("wrong boot evidence for a PowerMac-only plan")
    plan["entries"][0]["bundle"] = "ppc-guest-1"
    expected["entries"].append(["example", "link"])
    plan["entries"].append(dict(id="example", config="link", bundle="ppc-net-1", mutations=[]))
    summary["rows"].append(dict(summary["rows"][0], config="link", mutations={}))
    if read_plan() != ({"powermac"}, "none", False):
        raise Failure("split PowerPC plan rejected")
    with patch.dict(summary, rows=summary["rows"][:1]):
        try:
            read_plan()
        except ValueError:
            pass
        else:
            raise Failure("missing second PPC bundle accepted")
    with patch.dict(plan["entries"][0], bundle="x86-checks-1"), \
         patch.dict(plan["entries"][1], bundle="x86-checks-2"):
        if read_plan() != ({"powermac"}, "none", False):
            raise Failure("split x86 plan rejected")
    for field, changed in (("base", run["head_sha"]), ("entries", []),
                           ("selection", dict(expected, skipped={})),
                           ("identity", dict(plan["identity"], attempt="1"))):
        with patch.dict(plan, {field: changed}):
            try:
                read_plan()
            except ValueError:
                continue
            raise Failure(f"invalid selection {field} accepted")
    for field, changed in (("rc", 1), ("rows", []), ("selection", {}),
                           ("rows", [dict(summary["rows"][0], status="FAIL"), summary["rows"][1]]),
                           ("rows", [dict(summary["rows"][0], mutations={"extra": {"result": "RED"}}), summary["rows"][1]]),
                           ("identity", dict(summary["identity"], run="18")),
                           ("identity", dict(summary["identity"], attempt="1"))):
        with patch.dict(summary, {field: changed}):
            try:
                read_plan()
            except ValueError:
                continue
            raise Failure(f"invalid summary {field} accepted")


def verify_boot_inputs(root, write, commit):
    # Use real Git statuses and the same ownership lookup as the candidate.
    with (root / "build/sources/ownership.mk").open("a") as table:
        for directory in ("userland", "sys", "sdk", "tools", "boot", "assets"):
            table.write(f"OWN_DIRECTORY += {directory}|共通実装|-\nOWN_PLACEMENT += {directory}|共通実装\n")
    kernel = "sys/kern/main.c"
    write(kernel, "initial")
    start = commit("kernel")
    command = "userland/cmds/grep.c"
    write(command, "initial")
    commands = commit("command")
    write("docs/manpages/grep.1", "manual")
    write("userland/gshell/src/desktop.rs", "gui")
    safe = commit("manual and GUI")
    with patch.object(gate, "ROOT", root):
        def reasons(base, tip):
            plan = gate.comparison(root, [], base, tip, False)
            return gate.boot_reasons(base, tip, plan)

        if reasons(start, commands) or reasons(commands, safe):
            raise Failure("non-boot inputs require boots")
        last = safe
        for path in (kernel, "sys/dev/video/display.c", "boot/boot_main.c", "sdk/kapi.json",
                     "userland/shell/main.c", "userland/rust/libos32gui/src/lib.rs",
                     "sdk/crt/crt0.asm", "tools/mkiso.py", "assets/i18n/ja.po", "unknown"):
            write(path, "changed")
            tip = commit(path)
            if reasons(last, tip) != [path]:
                raise Failure("boot input skipped: " + path)
            last = tip
        if kernel not in reasons(start, last):
            raise Failure("mixed boot inputs skipped")
        (root / kernel).rename(root / "userland/cmds/new.c")
        renamed = commit("rename kernel to command")
        if reasons(last, renamed) != [kernel]:
            raise Failure("lost deleted boot input")
        (root / "userland/cmds/new.c").unlink()
        if reasons(last, commit("delete kernel")) != [kernel]:
            raise Failure("lost deleted boot input")


def verify_media_ancestor():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)

        def git(*args):
            return subprocess.check_output(["git", *args], cwd=root, text=True).strip()

        def write(path, text):
            target = root / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(text)

        def commit(message):
            git("add", ".")
            git("-c", "user.name=Media Test", "-c", "user.email=media@example.invalid",
                "-c", "commit.gpgsign=false", "commit", "-qm", message)
            return git("rev-parse", "HEAD")

        git("init", "-q")
        write("build/sources/ownership.mk",
              "OWN_DIRECTORY += docs|文書|-\nOWN_PLACEMENT += docs|文書\n"
              "OWN_DIRECTORY += .claude/skills|文書|-\nOWN_PLACEMENT += .claude/skills|文書\n")
        write("build/sdk.mk", "")
        for path in ("build/core.yaml", "userland/deploy.yaml"):
            write(path, "filesystem: {files: [{host: docs/product.md}]}\n")
        write("build/packages.yaml", "roots: {fdroot: {add: []}}")
        verify_boot_inputs(root, write, commit)
        write("docs/readme.md", "initial")
        write("docs/product.md", "initial")
        media = commit("media")
        write("docs/readme.md", "first docs change")
        docs = commit("docs with a VERIFIED marker")
        write("docs/readme.md", "second docs change")
        tip = commit("docs without a run")
        (root / "docs/readme.md").rename(root / "docs/renamed.md")
        renamed = commit("renames a document")
        (root / "docs/renamed.md").unlink()
        deleted = commit("deletes a document")
        git("checkout", "-q", "--detach", tip)
        (root / "docs/product.md").unlink()
        product_deleted = commit("deletes a media input")
        git("checkout", "-q", "--detach", tip)
        write("docs/product.md", "changed product input")
        mixed = commit("changes a media input despite the path being under docs")
        git("checkout", "-q", "--detach", tip)
        write(".claude/skills/tool.py", "print(1)")
        script = commit("adds a script inside a documentation directory")

        fake = root / "bin/gh"
        write("bin/gh", """#!/bin/bash
case "$1 $2" in
    'auth status') exit 0 ;;
    'run list')
        while [[ "$1" != --commit && $# -gt 1 ]]; do shift; done
        case "$2" in
            "$MEDIA")
                printf '[{"databaseId":21,"headSha":"%s","headBranch":"main","createdAt":"now"},' "$2"
                printf '{"databaseId":19,"headSha":"%s","headBranch":"wt/int-media","createdAt":"earlier"}]\n' "$2"
                exit 0
                ;;
            "$DOCS") id=20 ;;
            *) echo '[]'; exit 0 ;;
        esac
        printf '[{"databaseId":%s,"headSha":"%s","headBranch":"main","createdAt":"now"}]\n' "$id" "$2"
        ;;
    'api --paginate')
        case "$3" in
            */19/artifacts*) printf 'os32-wt-int-media-%.7s-a2\nverified-%s-a2\n' "$MEDIA" "$MEDIA" ;;
            */21/artifacts*) printf 'verified-%s-a2\n' "$MEDIA" ;;
            */20/artifacts*) printf 'verified-%s-a2\n' "$DOCS" ;;
            *) exit 2 ;;
        esac
        ;;
    'api repos/'*) echo '{"run_attempt":2,"status":"completed"}' ;;
    *) exit 2 ;;
esac
""")
        fake.chmod(0o755)
        env = dict(os.environ, PATH=str(fake.parent) + os.pathsep + os.environ["PATH"],
                   MEDIA=media, DOCS=docs)
        command = ["bash", ROOT / "tools/ci_fetch.sh", "--dry-run", "--media-ancestor", "--sha"]
        for candidate in (tip[:12], renamed, deleted):
            result = subprocess.run([*command, candidate], cwd=root, env=env, capture_output=True, text=True)
            if result.returncode != 0 or f"media:     {media}" not in result.stdout \
                    or f"artifact: os32-wt-int-media-{media[:7]}-a2" not in result.stdout:
                raise Failure(f"docs ancestry did not select media: {candidate}: {result.stdout}{result.stderr}")

        for candidate in (mixed, script, product_deleted):
            result = subprocess.run([*command, candidate], cwd=root, env=env, capture_output=True, text=True)
            if result.returncode != 1 or "文書以外の差分" not in result.stderr or "artifact:" in result.stdout:
                raise Failure(f"non-doc ancestry was not refused: {result.stdout}{result.stderr}")


def verify_candidate_fetch():
    """Exercise the fetch command and candidate verifier with a local Actions API."""
    from tests.support.impact import comparison
    from tools.ownership import git

    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        main_tree, candidate = folder / "main", folder / "candidate"
        main_tree.mkdir()
        def write(tree, path, data):
            target = tree / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(data)
        def commit(tree):
            git(tree, "add", "-A")
            git(tree, "-c", "user.name=Gate Test", "-c", "user.email=gate@example.invalid",
                "-c", "commit.gpgsign=false", "commit", "-qm", "fixture")
            return git(tree, "rev-parse", "HEAD").decode().strip()

        git(main_tree, "init", "-q")
        verifier = "tools/ci/land_gate.py"
        write(main_tree, verifier, 'raise SystemExit("base verifier")\n')
        write(main_tree, "tools/ci_fetch.sh", (ROOT / "tools/ci_fetch.sh").read_text())
        write(main_tree, "build/sources/ownership.mk",
              "OWN_DIRECTORY += docs|文書|-\nOWN_PLACEMENT += docs|文書\n"
              "OWN_DIRECTORY += tools|開発・検査用実装|-\nOWN_PLACEMENT += tools|開発・検査用実装\n")
        comparator = "tools/ci/compare_install_iso.py"
        write(main_tree, comparator, "pass\n")
        write(main_tree, "build/sdk.mk", "")
        for path in ("userland/deploy.yaml", "build/core.yaml"):
            write(main_tree, path, "filesystem: {files: [{host: docs/product.md}]}\n")
        write(main_tree, "build/packages.yaml", "roots: {fdroot: {add: []}}")
        write(main_tree, "docs/product.md", "deployed")
        write(main_tree, "docs/spec.md", "# Fixture\n")
        write(main_tree, "tests/tools/example.py", "pass\n")
        write(main_tree, "tests/registry.config_sources.toml", "")
        write(main_tree, "tests/registry.toml", """[[check]]
id = "example"
class = "devtool"
subsystem = "tools"
level = "M"
sources = ["tools/ci/compare_install_iso.py"]
weekly_only = ["local"]
arch = {host=["local"]}
spec = {path="docs/spec.md", section="Fixture"}
environment = "python"
needs = []
gates = ["main"]
expect = "fixture"
limits = "fixture"
mutations = [{id="example_bad", config="local", when="after_build", remove="tests/tools/example.py", fail="fixture"}]
""")
        write(main_tree, ".gitignore", "boot.log\nboot.medium\n")
        write(main_tree, "boot.medium", "media")
        write(main_tree, "boot.log", "shell")
        base = commit(main_tree)
        git(main_tree, "worktree", "add", "-q", "--detach", str(candidate), base)
        write(candidate, verifier, (ROOT / verifier).read_text())
        for source in ("tests/__init__.py", "tests/support/__init__.py", "tests/support/impact.py",
                       "tests/support/registry.py", "tests/support/documents.py", "tests/support/tracked.py",
                       "tools/ownership.py", "tools/deploy_manifests.py"):
            write(candidate, source, (ROOT / source).read_text())
        # The gate program belongs to the candidate. Only the deployed document
        # changes across the comparison base used for the synthetic Actions run.
        write(candidate, "boot.medium", "wrong candidate-relative medium")
        previous = commit(candidate)
        git(candidate, "update-ref", "refs/remotes/origin/main", previous)
        write(candidate, "docs/product.md", "updated")
        sha = commit(candidate)
        rows = gate.load(candidate)
        expected = comparison(candidate, rows, previous, sha, False, gate="main")
        if expected["entries"] or expected["pc98"] != "distribution" or not expected["powerpc"]:
            raise Failure("candidate rules did not narrow the deployed document plan")
        identity = dict(sha=sha, kapi_base=previous, run="19", attempt="2", gate="main", mutate=True)
        plan = dict(base=previous, selection=expected, entries=[], identity=identity)
        summary = dict(rc=0, errors=[], selection=expected, rows=[], identity=identity)
        repo = "owner/project"
        branch = "wt/int-test"
        run = dict(id=19, run_attempt=2, head_sha=sha, head_branch=branch,
                   head_repository=dict(full_name=repo), workflow_id=3, event="push",
                   status="completed", conclusion="success")
        medium = b"media"
        digest = hashlib.sha256(medium).hexdigest()

        def archive(ident, name, filename, data):
            path = folder / f"{ident}.zip"
            with zipfile.ZipFile(path, "w") as out:
                out.writestr(filename, data)
            return dict(id=ident, name=name, expired=False, size_in_bytes=path.stat().st_size,
                        digest="sha256:" + gate.digest(path))

        def media_archives(ident, sha, data):
            return [archive(ident, f"os32-wt-int-test-{sha[:7]}-a2", "os32_install.iso", data),
                    archive(ident+1, f"ppc-powermac-{sha}-a2", "boot.iso", data)]

        def publish(run, items, plan, summary, ident):
            items = items + [archive(ident, "plan-2", "plan.json", json.dumps(plan)),
                             archive(ident+1, f"verified-{run['head_sha']}-a2", "summary.json", json.dumps(summary))]
            write(folder, f"{run['id']}/run.json", json.dumps(run))
            write(folder, f"{run['id']}/artifacts.json", json.dumps(dict(total_count=len(items), artifacts=items)))
            return items

        media = media_archives(11, sha, medium)
        art = media[0]["name"]
        artifacts = publish(run, media, plan, summary, 13)
        boots = [dict(machine=machine, sha=sha, run_id=19, attempt=2, artifact_id=ident,
                      sha256=digest, result="success", reached="shell", log="boot.log",
                      media="boot.medium", filename=filename, selftest_fail=0, image="powermac")
                 for machine, ident, filename in (("pc98", 11, "os32_install.iso"), ("powermac", 12, "boot.iso"))]
        evidence = dict(sha=sha, run_id=19, attempt=2, boots=boots)
        write(folder, "records/evidence.json", json.dumps(evidence))
        write(folder, "list.json", json.dumps([dict(databaseId=19, headSha=sha, headBranch=branch, createdAt="now")]))
        write(folder, "names", "\n".join(item["name"] for item in artifacts))
        write(folder, "bin/gh", r"""#!/bin/bash
set -eu
case "$1 $2" in
  'auth status') exit 0 ;;
  'run list') cat "$FIXTURE/list.json" ;;
  'run download')
    dest=${!#}
    cp "$FIXTURE/main/boot.medium" "$dest/os32_install.iso"
    echo fixture > "$dest/BUILD_INFO.txt"
    (cd "$dest" && sha256sum os32_install.iso > SHA256SUMS) ;;
  'api --paginate') cat "$FIXTURE/names" ;;
  'api repos/'*)
    case "$2" in
      */workflows/*) echo '{"id":3}' ;;
      */runs/*/artifacts\?*) id=${2%/*}; cat "$FIXTURE/${id##*/}/artifacts.json" ;;
      */runs/*) cat "$FIXTURE/${2##*/}/run.json" ;;
      */artifacts/*/zip) id=${2%/zip}; cat "$FIXTURE/${id##*/}.zip" ;;
      *) exit 2 ;;
    esac ;;
  *) exit 2 ;;
esac
""")
        (folder / "bin/gh").chmod(0o755)
        env = dict(os.environ, FIXTURE=str(folder), PYTHONPATH="",
                   PYTHONDONTWRITEBYTECODE="1", PATH=str(folder / "bin") + os.pathsep + os.environ["PATH"])
        def fetch(tree, label, *args, accepted=True, state="ACCEPTED"):
            dest = folder / label
            result = subprocess.run(["bash", main_tree / "tools/ci_fetch.sh", "--sha", sha, "--branch", branch,
                                     "--repo", repo, "--dir", os.path.relpath(dest, tree), *args],
                                    cwd=tree, env=env, text=True, capture_output=True)
            if accepted:
                if result.returncode or state not in result.stdout or gate.digest(dest / art / "os32_install.iso") != digest:
                    raise Failure(f"{label} rejected: {result.stdout}{result.stderr}")
            elif not result.returncode or dest.exists() or "ACCEPTED" in result.stdout:
                raise Failure(f"{label} accepted")
        record = ("--evidence", "../records/evidence.json")
        explicit = (*record, "--candidate-tree", "../candidate")
        fetch(main_tree, "ordinary", state="VERIFIED")
        fetch(main_tree, "caller-relative", *explicit)
        write(folder, "records/evidence.json", json.dumps(dict(evidence, trial={})))
        fetch(main_tree, "trial-fetch", *explicit, accepted=False)
        write(folder, "records/evidence.json", json.dumps(evidence))
        # Supply the old CPU-bundle plan with a valid artifact digest.
        old_selection = impact(rows, ["docs/product.md"], Inventory(candidate))
        if old_selection["entries"] == expected["entries"]:
            raise Failure("fixture did not distinguish the base and candidate selectors")
        publish(run, media, dict(plan, selection=old_selection), summary, 13)
        fetch(main_tree, "old-plan", *explicit, accepted=False)
        publish(run, media, plan, summary, 13)
        fetch(main_tree, "main-head", *record, accepted=False)
        (main_tree / "boot.log").unlink()
        fetch(main_tree, "missing-log", *explicit, accepted=False)
        write(main_tree, "boot.log", "shell")
        write(main_tree, "boot.medium", "changed")
        fetch(main_tree, "altered-medium", *explicit, accepted=False)
        write(main_tree, "boot.medium", "media")
        write(candidate, "boot.medium", "media")
        write(candidate, "boot.log", "shell")
        fetch(candidate, "implicit", *record)
        write(candidate, verifier, (ROOT / verifier).read_text() + "\n")
        fetch(main_tree, "dirty-verifier", *explicit, accepted=False)
        git(candidate, "restore", verifier)
        git(candidate, "checkout", "-q", "--detach", previous)
        verdict = subprocess.run([sys.executable, "-B", verifier, sha, "--evidence", record[1]],
                                 cwd=candidate, env=dict(env, GITHUB_REPOSITORY=repo), capture_output=True)
        if verdict.returncode == 0 or b"candidate HEAD" not in verdict.stderr:
            raise Failure("candidate HEAD mismatch accepted")
        git(candidate, "checkout", "-q", "--detach", sha)
        for key, value in (("run_id", 20), ("attempt", 1), ("sha", base)):
            write(folder, "records/evidence.json", json.dumps(dict(evidence, **{key:value})))
            fetch(main_tree, "wrong-" + key, *explicit, accepted=False)

        # A comparator-only push has a weekly check and no distribution medium.
        git(candidate, "update-ref", "refs/remotes/origin/main", sha)
        write(candidate, comparator, "# comparator changed\n")
        tip = commit(candidate)
        selection = comparison(candidate, rows, sha, tip, False, gate="main")
        if selection["entries"] != [["example", "local"]] or selection["pc98"] != "none" or selection["powerpc"]:
            raise Failure("comparator-only selection differs")
        ident = dict(identity, sha=tip, kapi_base=sha)
        publish(dict(run, head_sha=tip), [], dict(plan, identity=ident, base=sha, selection=selection),
                dict(summary, identity=ident, selection=selection), 13)
        write(folder, "records/evidence.json", json.dumps(dict(evidence, sha=tip, boots=[])))
        verdict = subprocess.run([sys.executable, "-B", verifier, tip, *record], cwd=candidate,
                                 env=dict(env, GITHUB_REPOSITORY=repo), capture_output=True, text=True)
        if verdict.returncode or "ACCEPTED" not in verdict.stdout:
            raise Failure(f"comparator-only empty boots rejected: {verdict.stderr}")
        verify_trial(candidate, folder, write, commit, run, boots, media_archives, publish, env)


def verify_trial(tree, folder, write, commit, run, boots, media_archives, publish, env):
    from contextlib import chdir, redirect_stdout, redirect_stderr
    from functools import cache
    from tools.ownership import git
    import shutil

    registry = tree / "tests/registry.toml"
    template = registry.read_text().replace('weekly_only = ["local"]', '').replace('"python"', '"python-yaml"')
    before = ""
    for name in ("landing_evidence", "registry_fields", "test_registration"):
        write(tree, f"tests/tools/{name}.py", "pass")
        before += template.replace("example", name)
    (tree / "tests/tools/example.py").unlink()
    owner = tree / "build/sources/ownership.mk"
    owner.write_text(owner.read_text() + "OWN_DIRECTORY += tests|開発・検査用実装|-\nOWN_PLACEMENT += tests|開発・検査用実装\n")
    registry.write_text(before)
    (tree / "module").mkdir()
    git(tree, "update-index", "--add", "--cacheinfo", "160000", git(tree, "rev-parse", "HEAD").strip(), "module")
    b0 = commit(tree)
    registry.write_text(before + "\n")
    b = commit(tree)
    line = 'id = "landing_evidence"\n'
    marked = registry.read_text().replace(line, line + "parallel_mutations = true\n")
    image = "ghcr.io/ske-studio/os32-ci@sha256:" + "a"*64
    store = folder / "landed" / b
    source = folder / "source"
    runs, lists, plans, summaries, records = {}, {}, {}, {}, {}

    def prepare(rid, sha, base):
        runs[rid] = dict(run, id=rid, head_sha=sha)
        selection = gate.comparison(tree, gate.load(tree), base, sha, False)
        identity = dict(sha=sha, kapi_base=base, run=str(rid), attempt="2", gate="main", mutate=True)
        entries = [dict(id=k, config=c, mutations=[k+"_bad"]) for k,c in selection["entries"]]
        plans[rid] = dict(identity=identity, base=base, selection=selection, entries=entries)
        summaries[rid] = dict(identity=identity, selection=selection, ci_image=image, rc=0, errors=[],
            rows=[dict(e, status="PASS", mutations={e["id"]+"_bad":dict(result="RED")}) for e in entries])
        lists[rid] = media_archives(rid, sha, str(rid))
        lists[rid].extend(dict(id=rid+i, name=f"ppc-{p}-{sha}-a2", expired=False)
                          for i, p in enumerate(("core", "link", "sh", "link-sh", "neg1"), 2))
        records[rid] = dict(sha=sha, run_id=rid, attempt=2, boots=[
            dict(boot, sha=sha, run_id=rid, artifact_id=rid+i, media=str(source/"media"), log="log",
                 sha256=hashlib.sha256(str(rid).encode()).hexdigest()) for i,boot in enumerate(boots)])

    def save(rid, bind=True, count=2, **extra):
        write(store, "evidence.json", json.dumps(dict(records[rid], boots=records[rid]["boots"][:count], **extra)))
        for i in range(count):
            write(store, f"boots/{i}/media", str(rid))
            write(store, f"boots/{i}/log", "ok")
        if bind:
            ff = dict(base=b0, sha=b, run_id=rid, attempt=2, ci_image=image, evidence_sha256=gate.digest(store/"evidence.json"),
                      log_sha256=[gate.digest(store/f"boots/{i}/log") for i in range(count)])
            write(store, "ff.json", json.dumps(ff))
            return ff

    # Reuse the fake API only while its entire published input is unchanged.
    published = {}
    command = gate.command
    api_reply = cache(command)

    def request(*args, **kwargs):
        return (api_reply if args[:2] == ("gh", "api") else command)(*args, **kwargs)

    def verdict(label, data=None, flag=True, success=None):
        for rid in runs:
            inputs = runs[rid], lists[rid], plans[rid], summaries[rid]
            payload = json.dumps(inputs)
            if published.get(rid) != payload:
                publish(*inputs, rid+7)
                published[rid] = payload
                api_reply.cache_clear()
        data = candidate if data is None else data
        path = folder / "input.json"
        path.write_text(json.dumps(data))
        out, err = io.StringIO(), io.StringIO()
        argv = ["gate", data["sha"], "--evidence", str(path), "--evidence-root", str(source)]
        with patch.object(sys, "argv", argv + (["--trial-only"] if flag else [])), redirect_stdout(out), redirect_stderr(err):
            rc = gate.main()
        if not success and rc == 0 and out.getvalue().startswith("TRIAL_OK " if flag else "ACCEPTED "):
            raise Failure(label + " accepted")
        if rc != int(not success) or out.getvalue() != (success or ""):
            raise Failure(f"{label}: rc={rc} {out.getvalue()} {err.getvalue()}")
        print(label, rc, out.getvalue().strip() or err.getvalue().strip())

    # comparison reads only immutable revisions. Keep HEAD, status and origin/main live.
    with chdir(tree), patch.multiple(gate, ROOT=tree, LANDED=store.parent, command=request), \
            patch("tests.support.impact.git", cache(git)), \
            patch.dict(os.environ, env, GITHUB_REPOSITORY="owner/project"):
        git(tree, "update-ref", "refs/remotes/origin/main", b0)
        for rid in (111,333):
            prepare(rid, b, b0)
            write(source, "media", str(rid))
            write(source, "log", "ok")
            verdict(str(rid), records[rid], False, f"ACCEPTED {b} run={rid} attempt=2\n")
        git(tree, "update-ref", "refs/remotes/origin/main", b)
        registry.write_text(marked)
        c = commit(tree)
        prepare(222, c, b)
        trial = dict(sha=b, run_id=111, attempt=2, ci_image=image)
        normal = records[222]
        candidate = dict(normal, trial=trial, boots=[])
        write(source, "media", "222")
        for label, data, flag in (
                ("ordinary trial", dict(normal, trial=trial), False),
                ("null trial", dict(normal, trial=None), False),
                ("empty trial ordinary", candidate, False),
                ("missing trial", normal, True),
                ("null", dict(candidate, trial=None), True),
                ("trial boots", dict(candidate, boots=None), True),
                ("trial boots", dict(normal, trial=trial), True)):
            verdict(label, data, flag)
        verdict("ordinary", normal, False, f"ACCEPTED {c} run=222 attempt=2\n")
        ff = save(111)
        shutil.rmtree(source)
        verdict("deleted source", success=f"TRIAL_OK {c} run=222 attempt=2 boots_skipped=pc98,powermac baseline={b} "
                f"base={b0} baseline_run=111 baseline_attempt=2 ci_image={image}\n")
        write(source, "media", "111")
        write(source, "log", "ok")
        save(333, False)
        verdict("substitute run", dict(candidate, trial=dict(trial, run_id=333)))
        save(111)
        original = store/"evidence.json"
        original.write_bytes(original.read_bytes()+b" ")
        verdict("original bytes")
        for label, fields in (("partial baseline", dict(count=1)), ("trial chain", dict(trial=trial))):
            save(111, **fields)
            verdict(label)
        save(111)
        for key in ("accepted","root"):
            verdict(key, dict(candidate, trial=dict(trial, **{key:str(store)})))
        for key in ("log","media"):
            path = store/"boots/0"/key
            path.unlink()
            verdict("missing "+key)
            path.symlink_to(source/key)
            verdict("linked "+key)
            path.unlink()
            path.write_text("ox" if key=="log" else "112")
            verdict("altered "+key)
            save(111)
        for fields in (dict(log_sha256=[]), dict(log_sha256=ff["log_sha256"]*2), dict(base=b), dict(attempt=1)):
            write(store, "ff.json", json.dumps(dict(ff, **fields)))
            verdict("invalid ff")
        save(111)
        for rid in (111,222):
            items = lists[rid]
            core = items.pop(2)
            verdict(f"missing {rid} core")
            items.insert(2, core)
            for fields in (dict(expired=True), dict(name=core["name"][:-1]+"1")):
                with patch.dict(core, fields):
                    verdict("wrong core")
            items.append(dict(core,id=rid+9))
            verdict("duplicate core")
            items.pop()
            with patch.dict(runs[rid], run_attempt=3):
                verdict("stale attempt")
        mutations = summaries[222]["rows"][0]["mutations"]
        for label, target, fields in (
                *(("trial image", summaries[222], dict(ci_image=ref)) for ref in (image[:-1]+"b", "", None)),
                ("trial plan", plans[222], dict(selection={})),
                ("trial red", next(iter(mutations.values())), dict(result="UNDETECTED"))):
            with patch.dict(target, fields):
                verdict(label)
        with patch.dict(summaries[222]):
            del summaries[222]["ci_image"]
            verdict("missing image")
        with patch.dict(mutations, clear=True):
            verdict("missing mutation")

        def reject_edit(label):
            tip = commit(tree)
            try:
                gate.trial_rows(b, tip)
            except ValueError:
                git(tree, "checkout", "-q", "--detach", c)
                return
            raise Failure(label+" accepted")

        write(tree, "tools/other.py", "extra")
        reject_edit("extra path")
        (tree/"docs/product.md").rename(tree/"docs/other.md")
        reject_edit("rename")
        (tree/"docs/product.md").unlink()
        reject_edit("delete")
        git(tree, "update-index", "--cacheinfo", "160000", b.encode(), "module")
        reject_edit("submodule")
        write(tree, "tests/registry.config_sources.toml", "# extra change")
        reject_edit("generated table")
        registry.chmod(0o755)
        reject_edit("registry mode")
        for text in (marked+" ", marked.replace("sources = [", 'sources = ["added", ', 1),
                     marked.replace('fail="fixture"', 'fail="different"'),
                     marked.replace('id = "registry_fields"', 'id = "registry_fields"\nparallel_mutations = true'),
                     marked.replace(line, line+"x86_seconds = {}\n"), before.replace('id = "registry_fields"',
                     'id = "registry_fields"\nparallel_mutations = true')):
            registry.write_text(text)
            reject_edit("extra edit")
        try:
            gate.trial_rows(b,b)
        except ValueError:
            return
        raise Failure("no diff accepted")


def verify(config):
    sha = "a" * 40
    repo = "owner/project"
    run = dict(id=19, run_attempt=2, head_sha=sha, event="push", workflow_id=3,
               head_branch="wt/int-example", head_repository={"full_name": repo},
               status="completed", conclusion="success")

    selection_artifact(run)
    verify_media_ancestor()
    evidence = dict(sha=sha, run_id=19, attempt=2,
                    boots=[dict(machine=m, sha=sha) for m in ("pc98", "powermac")])

    boot = dict(machine="pc98", sha=sha, run_id=19, attempt=2, artifact_id=1,
                sha256="digest", result="success", reached="shell", log=__file__, media=__file__)
    with patch.object(gate, "medium_digest", return_value="digest"), patch.object(gate, "digest", return_value="digest"):
        gate.verify_boot("", run, [], "distribution", dict(boot, selftest_fail=0))
        gate.verify_boot("", run, [], "distribution", dict(boot, machine="powermac"))
        fd = dict(boot, boot_kind="fd", filename="os32_boot.d88", ver_commit=sha[:7],
                  ver_image_crc="12ab3456", ver_loader="FD")
        gate.verify_boot("", run, [], "fd", fd)
        for plan, record, message in (
                ("distribution", dict(fd, selftest_fail=0), "FD accepted for distribution"),
                ("fd", dict(boot, selftest_fail=0), "HDD accepted for FD plan"),
                ("fd", dict(fd, ver_commit="b" * 7), "wrong FD Commit accepted"),
                ("fd", dict(fd, ver_commit=""), "missing FD Commit accepted"),
                ("fd", dict(fd, ver_image_crc=""), "missing FD Image CRC accepted"),
                ("fd", dict(fd, ver_loader="HDD"), "wrong FD loader accepted")):
            try:
                gate.verify_boot("", run, [], plan, record)
            except ValueError:
                continue
            raise Failure(message)
        for extra in ({}, {"selftest_fail": 1}, {"selftest_fail": False}, {"selftest_fail": "0"}):
            try:
                gate.verify_boot("", run, [], "distribution", dict(boot, **extra))
            except ValueError as exc:
                if "selftest_fail" in str(exc):
                    continue
                raise
            raise Failure("invalid PC-98 selftest count accepted")

    with tempfile.TemporaryDirectory() as tmp:
        fake = Path(tmp) / "gh"
        fake.write_text("""#!/bin/bash
case "$1 $2" in
    'auth status') exit 0 ;;
    'run list') echo '[{"databaseId":19,"headSha":"%s","headBranch":"wt/int-example","createdAt":"now"}]' ;;
    'api --paginate') echo "$NAMES" ;;
    'api repos/'*) echo '{"run_attempt":2,"status":"completed"}' ;;
    *) exit 2 ;;
esac
""" % sha)
        fake.chmod(0o755)
        product = f"os32-wt-int-example-{sha[:7]}-a2"
        for names, options, rc, state in (
            ([product], [], 1, "BUILT"),
            ([product], ["--allow-built"], 0, "BUILT"),
            ([product, f"verified-{sha}-a1"], [], 1, "BUILT"),
            ([product, f"verified-{sha}-a2"], [], 0, "VERIFIED"),
        ):
            result = subprocess.run(["bash", ROOT / "tools/ci_fetch.sh", "--dry-run", *options],
                env=dict(os.environ, PATH=tmp + os.pathsep + os.environ["PATH"], NAMES="\n".join(names)),
                capture_output=True, text=True)
            if result.returncode != rc or state not in result.stdout + result.stderr:
                raise Failure(f"incorrect fetch policy for {state}: {result.stdout}{result.stderr}")

    def api(url):
        return {f"repos/{repo}/actions/workflows/restructure-build.yml": {"id": 3},
                f"repos/{repo}/actions/runs/19": run}[url]

    artifacts = [dict(name=f"verified-{sha}-a2", expired=False)]

    def pages(url, field, query):
        if (url, field, query) != (f"repos/{repo}/actions/runs/19/artifacts", "artifacts", {}):
            raise Failure("unexpected evidence query")
        return artifacts

    with patch.object(gate, "api", side_effect=api), patch.object(gate, "pages", side_effect=pages), \
         patch.object(gate, "verify_boot") as verify_boot:
        try:
            gate.verify(repo, sha, evidence)
        except ValueError as exc:
            if "selection plan" not in str(exc):
                raise
        else:
            raise Failure("missing selection plan accepted")
        with patch.object(gate, "planned_boots", return_value=({"pc98", "powermac"}, "distribution", False)):
            if not gate.verify(repo, sha, dict(evidence, boots=[])):
                raise Failure("empty machine boot evidence accepted")
            verify_verdict(gate, repo, sha, evidence, run, artifacts, verify_boot)

        with patch.object(gate, "planned_boots", return_value=({"pc98", "powermac"}, "distribution", True)):
            verify_boot.reset_mock()
            if gate.verify(repo, sha, dict(evidence, boots=[])) or gate.verify(repo, sha, evidence):
                raise Failure("optional boot evidence rejected")
            verify_boot.assert_called_once_with(f"repos/{repo}/actions", run, artifacts, "distribution", evidence["boots"][0])

        def docs_verdict(docs_artifacts):
            with patch.object(gate, "pages", return_value=docs_artifacts):
                return gate.verify(repo, sha, dict(evidence, boots=[]))

        selection_artifact(run, docs_verdict)
    verify_candidate_fetch()


def verify_verdict(gate, repo, sha, evidence, run, artifacts, verify_boot):
    if gate.verify(repo, sha, evidence):
        raise Failure("complete integration evidence rejected")
    if [call.args[-1] for call in verify_boot.call_args_list] != evidence["boots"]:
        raise Failure("boot evidence unchecked")
    for field, value in (("run_attempt", 3), ("id", 20), ("head_sha", "b" * 40),
                         ("status", "in_progress"), ("conclusion", "failure")):
        with patch.dict(run, {field: value}):
            try:
                gate.verify(repo, sha, evidence)
            except ValueError:
                continue
            raise Failure(f"invalid {field} accepted")
    marker = artifacts.pop()
    try:
        gate.verify(repo, sha, evidence)
    except ValueError as exc:
        if "VERIFIED required" not in str(exc):
            raise
    else:
        raise Failure("BUILT accepted for landing")
    artifacts.append(marker)
    evidence["boots"].pop()
    if not gate.verify(repo, sha, evidence):
        raise Failure("missing PowerMac boot accepted")


if __name__ == "__main__":
    main(lambda config: None, verify)
