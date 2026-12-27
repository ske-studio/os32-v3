#!/bin/bash
# 候補を手元で確かめて push し、restructure-build の run 番号を run.txt に書く (PM、2026-12-22)。落ちたら先へ進まない。
# 使い方: tools/ci/push_candidate.sh <候補の名> <a か b>   前提: その木の HEAD が候補、 ~/os32-tmp/run/<名>/base.txt
set -euo pipefail
n=$1; r=$HOME/os32-tmp/run/$n; base=$(cat $r/base.txt); t=${2:?作業木 a か b}; [[ $t = [ab] ]]; cd $HOME/wt/os32-v3/$t
export CROSS_DIR=/home/hight/opt/cross PPC_CROSS_DIR=/home/hight/opt/cross-ppc CCACHE_DIR=/home/hight/os32-tmp/ccache-shared
sha=$(git rev-parse HEAD); echo $sha > $r/sha.txt
if [[ $(git ls-tree HEAD -- os32-userland) == "160000 "* ]]; then
    git submodule update --init os32-userland
fi
# 使い回す木なので、前の枝の生成物を消してから組む (U134)。
~/os32-tmp/bin/omake clean > $r/clean.log 2>&1; rm -rf build/out
~/os32-tmp/bin/omake -j4 all > $r/make98.log 2>&1; echo "pc98 ok"
~/os32-tmp/bin/omake -j4 ARCH=ppc PLATFORM=powermac all > $r/makeppc.log 2>&1; echo "ppc ok"
~/os32-tmp/bin/omake -j4 ARCH=ppc PLATFORM=powermac IMAGE=kboot-link-sh all > $r/makelink-sh.log 2>&1; echo "link-sh ok"
# CI の host の束と同じ選び方・同じ関門で、変異なしに 1 回 (検査の表・文書の漏れはここで落ちるので、長い「触った検査」より先に回す)。
# 機種の境目の検査 3 本は、束を待つ間に並べて回す (U126)。
mkdir -p $r/tmp $r/tmp-edge
(TMPDIR=$r/tmp-edge python3 -B -m tests.infra.ci run --gate weekly --check x86_pcat_common_compile --check build_sources --check ppc_common_compile --output $r/edge > $r/edge.log 2>&1) & edge=$!
TMPDIR=$r/tmp OS32_CI_BASE=$base python3 -B -m tests.infra.ci run --bundle host --gate main --output $r/host > $r/host.log 2>&1 || { { grep -E ' (FAIL|ERROR) ' $r/host.log || tail -n 5 $r/host.log; } >&2; kill $edge 2>/dev/null; exit 1; }; echo "host ok"
wait $edge || { { grep -E ' (FAIL|ERROR) ' $r/edge.log || tail -n 5 $r/edge.log; } >&2; exit 1; }; echo "edge ok"
# 触った検査 (KAPI の生成物だけが理由の物も) を変異なしで 1 回 (U130)。
# 落ちた所を直して出し直す時は、前の回で合格した候補の SHA を TOUCHED_BASE に渡すと、その後の差分の分だけ回す。
mkdir -p $r/tmp-touched
touched=$(python3 -B .claude/skills/os32-touched-checks/touched_checks.py --base "${TOUCHED_BASE:-$base}" --push)
if [ -n "$touched" ]; then
  TMPDIR=$r/tmp-touched OS32_KAPI_BASE=$base python3 -B -m tests.infra.ci run $(sed 's/^/--check /' <<< "$touched") --output $r/touched > $r/touched.log 2>&1 || { { grep -E ' (FAIL|ERROR) ' $r/touched.log || tail -n 5 $r/touched.log; } >&2; exit 1; }
fi; echo "touched ok ($(grep -c . <<< "$touched" || true))"
python3 -B .claude/skills/os32-touched-checks/touched_checks.py --base $base --weekly-rows > $r/weekly.txt
[ -z "$(git status --porcelain --untracked-files=no)" ]
git fetch -q origin main; [ "$(git rev-parse origin/main)" = "$base" ]
git push -q -f origin $sha:refs/heads/wt/$n
id=""; for i in $(seq 1 20); do
  id=$(gh run list --workflow restructure-build --branch wt/$n --limit 5 --json databaseId,headSha -q ".[]|select(.headSha==\"$sha\")|.databaseId" | head -1); [ -n "$id" ] && break; sleep 10; done
[ -n "$id" ] || { echo "restructure-build の run が見つからない" >&2; exit 1; }
rm -rf $r/tmp $r/tmp-touched $r/tmp-edge
echo $id > $r/run.txt; echo "PUSHED $sha run=$id weekly=$(grep -c . $r/weekly.txt)"
