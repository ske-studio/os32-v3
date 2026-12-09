#!/usr/bin/env python3
"""PostToolUse (Edit/Write/MultiEdit): 書いた差分に [C2]・[HW1] の違反の形があれば Claude に知らせる。

止めはしない (編集は済んでいる)。exit 2 の stderr が Claude への指摘になる。見るのは今回書いた文字列だけ。
- [C2] sys/ のカーネル側 C で <string.h> や libc の strcpy/strcat/strncpy/sprintf を使う (kstring.h の k* を使う)
- [HW1] EGC (0x4A0-0x4AE)・GRCG (0x7C/0x7E) のポートを直に叩く (HAL を通す)
"""
import json
import re
import sys

C2_SKIP = ("sys/fs/fat/fatfs/",)  # 第三者のコード (自前の string.h を持つ)
C2 = re.compile(r'#\s*include\s*<string\.h>|(?<![\w.>])(strcpy|strcat|strncpy|strncat|sprintf|vsprintf)\s*\(')
HW1 = re.compile(r'\bout[bwl]?\w*\s*\(\s*0x0*(7c|7e|4a[0-9a-e])\b', re.I)


def main():
    data = json.load(sys.stdin)
    tool = data.get("tool_input", {})
    path = tool.get("file_path", "")
    if not re.search(r'\.(c|h|inc)$', path):
        return 0
    texts = [tool.get("new_string", ""), tool.get("content", "")]
    texts += [e.get("new_string", "") for e in tool.get("edits", []) or []]
    text = "\n".join(t for t in texts if t)
    rel = path.split("/os32-v3/", 1)[-1]
    rel = re.sub(r'^\.claude/worktrees/[^/]+/', '', rel)
    found = []
    if rel.startswith("sys/") and not rel.startswith(C2_SKIP):
        for m in C2.finditer(text):
            found.append(f"[C2] {m.group(0).strip()} — カーネルは newlib を持たない。sys/kern/kstring.h の kstrncpy/kstrncat/kstrlen/kstrcmp を使う")
    for m in HW1.finditer(text):
        found.append(f"[HW1] {m.group(0)} — EGC/GRCG のポートを直に叩かず HAL (gfx_present 等) を通す")
    if found:
        print(f"{rel}: 制約の形に当たった (docs/CONSTRAINTS.md)。意図して正しいなら理由を返答に書く:", file=sys.stderr)
        for f in dict.fromkeys(found):
            print("  " + f, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception:
        sys.exit(0)
