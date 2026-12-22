#!/bin/bash
# SessionStart (compact・startup・resume): 主の checkout を最新の main に進め、PM の運用の要点・main に入る前の決め事・現在地を出す。
# 進めるのは、主の checkout (作業木でない) に変更が無く、main か detached で、早送りになる時だけ。ほかは遅れを警告する。
# 要点は docs/tasks/agents/PM_BRIEF.md (60 行以内)、未取り込みは ~/os32-tmp/run/PM_PENDING.md。
root=$(git rev-parse --show-toplevel 2>/dev/null) || exit 0
sync_rules() {
  local rules="CLAUDE.md AGENTS.md .claude docs/CONSTRAINTS.md docs/POLICY_DEV.md docs/POLICY_CI.md docs/POLICY_DEBUG.md docs/tasks/agents docs/tasks/restructure/DECISIONS.md"
  local old new n br gd st why="" f
  if ! timeout 20 git -C "$root" fetch -q origin main 2>/dev/null; then
    echo "!! origin/main を取れない (回線)。規則が古いかもしれない。"; return
  fi
  old=$(git -C "$root" rev-parse HEAD) && new=$(git -C "$root" rev-parse origin/main) && gd=$(git -C "$root" rev-parse --absolute-git-dir) || { echo "!! git の状態を読めない。規則の同期をしていない。"; return; }
  n=$(git -C "$root" rev-list --count "$old..$new")
  [ "$n" = 0 ] && { echo "規則: 最新の main を含む。"; return; }
  br=$(git -C "$root" symbolic-ref -q --short HEAD)
  for f in index.lock MERGE_HEAD CHERRY_PICK_HEAD REVERT_HEAD BISECT_LOG rebase-merge rebase-apply; do [ -e "$gd/$f" ] && why="git の作業の途中 ($f) なので"; done
  if [ -n "$why" ]; then :
  elif [ "$(basename "$(dirname "$gd")")" = worktrees ]; then why="作業木なので"
  elif ! st=$(git -C "$root" status --porcelain --untracked-files=no --ignore-submodules=dirty); then why="状態を読めないので"
  elif [ -n "$st" ]; then why="変更があるので"
  elif [ -n "$br" ] && [ "$br" != main ]; then why="枝 $br の上なので"
  elif ! git -C "$root" merge-base --is-ancestor "$old" "$new"; then why="main に無いコミットがあるので"
  elif ! timeout 60 git -C "$root" merge -q --ff-only --no-overwrite-ignore "$new" >/dev/null 2>&1; then why="早送りに失敗したので"
  fi
  if [ -n "$why" ]; then echo "!! main から $n コミット遅れ。${why}進めていない。変わった規則は git show origin/main:<名前> で読む:"
  else echo "規則: main を $n コミット進めた (${old:0:9} → ${new:0:9})。変わった規則を読み直す:"; fi
  f=$(git -C "$root" diff --name-only "$old...$new" -- $rules)
  [ -z "$f" ] && { echo "- 規則の変更なし"; return; }
  echo "$f" | sed 's/^/- /' | head -20
  [ "$(echo "$f" | wc -l)" -gt 20 ] && echo "- ほか $(( $(echo "$f" | wc -l) - 20 )) 件"
}
echo "## 規則の同期 (自動)"
sync_rules
b="$root/docs/tasks/agents/PM_BRIEF.md"; p="$HOME/os32-tmp/run/PM_PENDING.md"
echo "## PM の運用の要点 (自動。本文は各行の指し先)"
[ -f "$b" ] && sed -n '/^## 1\./,$p' "$b"
[ -s "$p" ] && { echo "## main に入っていない決め事 ($(grep -c '^- ' "$p") 件。先に読む)"; cat "$p"; }
echo "## 現在地 (機械)"
git -C "$root" log -3 --date=format:'%m-%d %H:%M' --format='%h %ad %<(100,trunc)%s'
git -C "$root" worktree list | head -15
since=$(git -C "$root" log -1 --format=%cI -- "$b" 2>/dev/null)
if [ -n "$since" ]; then
  n=$(git -C "$root" log --since="$since" --oneline -- docs/tasks/agents/ROLES.md docs/POLICY_DEV.md docs/tasks/restructure/DECISIONS.md | wc -l)
  [ "$n" -gt 0 ] && echo "!! 要点より後に正典が $n 回変わっています。要点を見直してください。"
fi
[ -n "$(find "$p" -mmin +1440 2>/dev/null)" ] && echo "!! 未取り込みの決め事が 24 時間以上そのままです。"
exit 0
