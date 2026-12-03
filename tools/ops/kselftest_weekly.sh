#!/usr/bin/env bash
# Run from the weekly job's detached candidate checkout on pc98emu.
set -euo pipefail
out=${1:?usage: kselftest_weekly.sh NEW_OUTPUT_DIR SLOT_INI}
ini=${2:?specify the reserved slot ini}
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
sha=$(git -C "$root" rev-parse HEAD)
mkdir "$out"
"$root/tools/ci_fetch.sh" --sha "$sha" --dir "$out/artifacts" | tee "$out/fetch.log"
artifacts=("$out"/artifacts/*)
[[ ${#artifacts[@]} == 1 ]]
python3 -B "$root/tools/ops/kselftest_hdd.py" --artifact "${artifacts[0]}" --sha "$sha" \
    --mode weekly --ini "$ini" --out "$out/hdd"
