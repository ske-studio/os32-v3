#!/bin/bash
# PreToolUse (Bash): [D1] NP21/W が動いている間は NHD とブート領域への配備を拒否する。
# 対象: make の deploy-kernel / deploy-boot / nhd-* (HostDrv だけの make deploy は対象外)。
input=$(cat)
cmd=$(printf '%s' "$input" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("tool_input",{}).get("command",""))' 2>/dev/null)
printf '%s' "$cmd" | grep -Eq '(^|[;&|[:space:]])make([[:space:]]+[^;&|]*)?[[:space:]](deploy-kernel|deploy-boot|nhd-[a-z0-9-]+)\b' || exit 0
command -v tasklist.exe >/dev/null 2>&1 || { echo "[D1] tasklist.exe が無く NP21/W の停止を確かめられない。停止を確かめてから手で実行する" >&2; exit 2; }
if tasklist.exe /NH 2>/dev/null | grep -qi '^np21'; then
    echo "[D1] NP21/W が動いている。停止してから NHD に配備する (docs/CONSTRAINTS.md [D1])" >&2
    exit 2
fi
exit 0
