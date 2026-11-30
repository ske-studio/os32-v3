"""Classify explicit OF words on a single command line."""

import re

NVRAM = set("setenv $setenv set-default set-defaults nvalias nvunalias nvedit nvstore reset-nvram".split())


def tokens(line):
    pos = 0
    while match := re.search(r"\S+", line[pos:]):
        word = match.group()
        pos += match.end()
        if word == "\\":
            break
        if word == "(":
            end = line.find(")", pos)
            if end < 0:
                break
            pos = end + 1
        elif word in ('."', 's"', '"'):
            end = line.find('"', pos)
            if end < 0:
                break
            yield "display" if word == '."' else "string", line[pos+1:end]
            pos = end + 1
        elif word.startswith('"') and word.endswith('"'):
            yield "string", word[1:-1]
        else:
            yield "word", word


def denied(line, allow, approval_ref):
    risks = {}
    previous = None
    before_previous = None
    block_write = False
    for kind, word in tokens(line.lower()):
        if kind == "word":
            if word in NVRAM:
                risks["nvram"] = f"{word} は NVRAM 設定を変更する"
            if word in ("call-method", "$call-method"):
                if previous in (("string", "write"), ("string", "write-blocks")):
                    block_write = True
                elif before_previous in (("string", "write"), ("string", "write-blocks")) and previous[0] == "word":
                    block_write = True
        if kind == "word" and word == "write-blocks":
            block_write = True
        before_previous, previous = previous, (kind, word)
    if block_write:
        risks["block-write"] = "装置への書込みメソッドを呼ぶ"
    return [reason for category, reason in risks.items()
            if category not in allow or not approval_ref.strip()]
