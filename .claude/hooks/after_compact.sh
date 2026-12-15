#!/bin/bash
# SessionStart (compact・startup・resume): PM の運用の要点・main に入る前の決め事・現在地を出す。読むだけ。
# 要点は docs/tasks/agents/PM_BRIEF.md (60 行以内)、未取り込みは ~/os32-tmp/run/PM_PENDING.md。
root=$(git rev-parse --show-toplevel 2>/dev/null) || exit 0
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
