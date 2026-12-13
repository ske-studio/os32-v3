# 期待の出所: docs/design/tools/ci/LANDING_TRIAL.md §4。
"""Exercise the distribution step and the plan image passed to collect."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

import yaml

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra import ci
from tests.support.media import Failure, main


def check(value, why):
    if not value:
        raise Failure(why)


def verify_image(output):
    # Write a real bundle without a guest build, then collect it with the plan job's outputs.
    row = dict(id="last", subsystem="infra", gates=["push"], mutations=[], sources=[],
               arch={"ppc": ["test"]}, level="L4", environment="qemu-ppc")
    image = "ghcr.io/ske-studio/os32-ci@sha256:" + "a" * 64
    jobs = {job: dict(result="skipped") for job in ("artifacts", "powerpc", "checks-host", "checks-x86-early", "checks-x86-late")}
    jobs.update({"plan": dict(result="success", outputs=dict(ci_image=image, x86_early="[]", x86_late="[]")), "checks-ppc": dict(result="success")})
    selected = dict(entries=[["last", "test"]], skipped={}, omitted_products={}, pc98="none", powerpc=[])
    with (patch.object(ci, "load", return_value=[row]), patch.object(ci, "snapshot"),
          patch.object(ci, "Inventory"), patch.object(ci, "comparison", return_value=selected),
          patch.dict(ci.os.environ, OS32_CI_BASE="", OS32_JOB_RESULTS=json.dumps(jobs)),
          patch.object(ci.subprocess, "check_output", return_value="fixture 0"), redirect_stdout(io.StringIO())):
        for command, options in (("run", []), ("collect", ["--base", "base"])):
            argv = ["ci", command, "--full", "--output", str(output), "--bundle", "ppc-guest-1", *options]
            with patch.object(sys, "argv", argv):
                check(ci.main() == 0, f"{command} job results rejected")
    check(json.loads((output / "summary.json").read_text()).get("ci_image") == image, "lost plan image")


def verify(config):
    workflow = yaml.safe_load(Path(".github/workflows/restructure-build.yml").read_text())
    scripts = [step["run"].splitlines() for step in workflow["jobs"]["artifacts"]["steps"]
               if step.get("if") == "needs.plan.outputs.pc98 == 'distribution'" and "run" in step]
    rebuild = 'SOURCE_DATE_EPOCH="$SOURCE_DATE_EPOCH" python3 -B tools/ppc/boot_media.py unified "$RUNNER_TEMP/rebuilt.iso" packages build/out/install-inputs'
    compare = 'python3 -B tools/ci/compare_install_iso.py images/os32_install.iso "$RUNNER_TEMP/rebuilt.iso"'
    check(any(rebuild in lines for lines in scripts), "missing independent rebuild")
    deploy = next((lines for lines in scripts if rebuild in lines and compare in lines[lines.index(rebuild)+1:]), None)
    check(deploy, "missing rebuilt ISO comparison")
    # Run the same distribution step twice, changing only the comparator's exit status.
    stubs = """
    mkdir() { :; }
    nproc() { echo 1; }
    make() { :; }
    python3() { [[ $2 != tools/ci/compare_install_iso.py ]] || return "$COMPARE_RC"; }
    test() { :; }
    """
    with tempfile.TemporaryDirectory() as tmp:
        for rc in (0, 1):
            result = subprocess.run(["/bin/bash", "-eo", "pipefail", "-c", stubs + "\n".join(deploy)],
                                    cwd=tmp, env=dict(PATH=tmp, CROSS_DIR=tmp, RUNNER_TEMP=tmp, COMPARE_RC=str(rc)))
            check(result.returncode == rc, "masked ISO comparison failure" if rc else "distribution step failed")
        verify_image(Path(tmp) / "results")


if __name__ == "__main__":
    main(lambda config: None, verify)
