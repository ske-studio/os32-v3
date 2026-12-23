#!/bin/bash
# main に入れた版に、受入の結果の注釈つきタグを付けて push する (DECISIONS U102)。
# 使い方: tools/ci/tag_version.sh <good|bad|ra266|g4> <候補の名 例 20261223i> <main の SHA> <説明のファイル>
set -euo pipefail
k=$1; n=$2; sha=$3; f=$4; cd "$(git rev-parse --show-toplevel)"
case $k in good|bad|ra266|g4) ;; *) echo "種類は good・bad・ra266・g4"; exit 1;; esac
[ -s "$f" ] || { echo "説明が空"; exit 1; }
git fetch -q origin main; sha=$(git rev-parse --verify "$sha^{commit}"); git merge-base --is-ancestor "$sha" origin/main || { echo "main に無い SHA"; exit 1; }
t=$k-$n; [ -z "$(git ls-remote --tags origin "refs/tags/$t")" ] || { echo "$t は既に有る (動かさない)"; exit 1; }
git tag -a "$t" "$sha" -F "$f"; git push -q origin "refs/tags/$t"; echo "TAGGED $t ${sha:0:9}"
